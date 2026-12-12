#include "filter/Preferences.h"
#include "effects/Scripts.h"
#include <sddl.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <tuple>
#include <set>

namespace zp::prefs {
namespace {
constexpr wchar_t key[] = L"Software\\Inmatrix\\ZPAudViz";
constexpr wchar_t snapshotName[] = L"SettingsV1";
constexpr size_t maxEntries = 8192;
static_assert(sizeof(Header) == 56 && sizeof(Entry) == 152 &&
              effects::MaxParameters == ZP_SETTINGS_MAX_VALUES);

bool Missing(LSTATUS status) {
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
}
LSTATUS Read(const wchar_t* name, DWORD type, void* dest, DWORD& bytes) {
    return RegGetValueW(HKEY_CURRENT_USER, key, name, type, nullptr, dest, &bytes);
}
// The mutex spans 32/64-bit processes and logon sessions for this Windows account.
// A process dying under the mutex leaves either the old or new single registry value.
struct WriterLock {
    HANDLE handle{};
    bool owned{};
    ~WriterLock() {
        if (owned)
            ReleaseMutex(handle);
        if (handle)
            CloseHandle(handle);
    }
    bool Take() {
        HANDLE token{};
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;
        alignas(TOKEN_USER) BYTE data[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
        DWORD used{};
        const BOOL ok = GetTokenInformation(token, TokenUser, data, sizeof(data), &used);
        CloseHandle(token);
        LPWSTR sid{};
        if (!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data)->User.Sid, &sid))
            return false;
        wchar_t name[256]{};
        swprintf_s(name, L"Global\\ZPAudViz.Preferences.1.%s", sid);
        LocalFree(sid);
        handle = CreateMutexExW(nullptr, name, 0, SYNCHRONIZE | MUTEX_MODIFY_STATE);
        if (!handle)
            return false;
        const DWORD wait = WaitForSingleObject(handle, 10000);
        return owned = (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED);
    }
};

HRESULT Save(const Store& store) {
    if (store.entries.size() > maxEntries)
        return ZP_E_SETTINGS_STORAGE;
    const size_t size = sizeof(Header) + sizeof(Entry) * store.entries.size();
    std::vector<BYTE> bytes(size);
    memcpy(bytes.data(), &store.header, sizeof(Header));
    if (!store.entries.empty())
        memcpy(bytes.data() + sizeof(Header), store.entries.data(), size - sizeof(Header));
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, snapshotName, REG_BINARY, bytes.data(),
                           static_cast<DWORD>(size)) == ERROR_SUCCESS
               ? S_OK
               : ZP_E_SETTINGS_STORAGE;
}
HRESULT ApplyEdit(Store& store, const ZPSettingsEdit& e, uint64_t next, unsigned& changed) {
    auto& h = store.header;
    changed = 0;
    if (e.field != ZP_SETTINGS_PARAMETER && (e.parameterId || e.value != 0))
        return E_INVALIDARG;
    if (e.field != ZP_SETTINGS_RATE && e.second)
        return E_INVALIDARG;
    if (e.field == ZP_SETTINGS_RATE || e.field == ZP_SETTINGS_LIMIT) {
        if (e.effectId)
            return E_INVALIDARG;
        if (e.field == ZP_SETTINGS_RATE) {
            if (!ValidRate(e.first, e.second))
                return E_INVALIDARG;
            if (e.first == h.num && e.second == h.den)
                return S_OK;
            h.num = e.first;
            h.den = e.second;
            h.rateRevision = next;
        } else {
            if (!ValidLimit(e.first))
                return E_INVALIDARG;
            if (h.limit == e.first)
                return S_OK;
            h.limit = e.first;
            h.limitRevision = next;
        }
    } else {
        if (e.field != ZP_SETTINGS_STARTUP && e.field != ZP_SETTINGS_QUALITY &&
            e.field != ZP_SETTINGS_PARAMETER)
            return E_INVALIDARG;
        const auto* definition = effects::Find(e.effectId);
        if (!definition)
            return ZP_E_EFFECT_NOT_AVAILABLE;
        if (e.field == ZP_SETTINGS_STARTUP) {
            if (e.first)
                return E_INVALIDARG;
            if (h.startup == e.effectId)
                return S_OK;
            h.startup = e.effectId;
            h.startupRevision = next;
        } else {
            auto it = std::find_if(store.entries.begin(), store.entries.end(),
                                   [&](const Entry& entry) { return entry.tuning.id == e.effectId; });
            Entry normalized;
            HRESULT hr = store.Tuning(e.effectId, normalized);
            if (FAILED(hr))
                return hr;
            if (it == store.entries.end()) {
                store.entries.push_back(normalized);
                it = store.entries.end() - 1;
            } else
                *it = normalized;
            auto& tuning = it->tuning;
            if (e.field == ZP_SETTINGS_QUALITY) {
                if (definition->family == 9 || e.first > ZP_EFFECT_HIGH)
                    return E_INVALIDARG;
                if (tuning.quality == e.first)
                    return S_OK;
                tuning.quality = e.first;
                it->qualityRevision = next;
            } else {
                if (e.first)
                    return E_INVALIDARG;
                unsigned i = 0;
                while (i < definition->parameterCount && definition->parameters[i].id != e.parameterId)
                    ++i;
                if (i == definition->parameterCount ||
                    !effects::ValidValue(definition->parameters[i], e.value))
                    return E_INVALIDARG;
                if (tuning.controls[i].value == e.value)
                    return S_OK;
                tuning.controls[i].value = e.value;
                it->valueRevisions[i] = next;
            }
        }
    }
    changed = e.field;
    return S_OK;
}
} // namespace

HRESULT Store::Load() {
    header = {};
    entries.clear();
    // One successful read contains the revision and every field. Retry if a writer grew it.
    DWORD bytes{};
    LSTATUS status = Read(snapshotName, RRF_RT_REG_BINARY, nullptr, bytes);
    if (!Missing(status)) {
        for (unsigned retry = 0; retry < 8; ++retry) {
            if (status != ERROR_SUCCESS && status != ERROR_MORE_DATA)
                return ZP_E_SETTINGS_STORAGE;
            if (bytes < sizeof(Header) || bytes > sizeof(Header) + maxEntries * sizeof(Entry))
                return ZP_E_SETTINGS_STORAGE;
            std::vector<BYTE> blob(bytes);
            status = Read(snapshotName, RRF_RT_REG_BINARY, blob.data(), bytes);
            if (status == ERROR_MORE_DATA)
                continue;
            if (status != ERROR_SUCCESS || bytes < sizeof(Header) || (bytes - sizeof(Header)) % sizeof(Entry))
                return ZP_E_SETTINGS_STORAGE;
            memcpy(&header, blob.data(), sizeof(Header));
            if (!header.revision || !ValidRate(header.num, header.den) || !ValidLimit(header.limit))
                return ZP_E_SETTINGS_STORAGE;
            entries.resize((bytes - sizeof(Header)) / sizeof(Entry));
            if (!entries.empty())
                memcpy(entries.data(), blob.data() + sizeof(Header), bytes - sizeof(Header));
            for (auto& entry : entries)
                if (!entry.tuning.id || entry.tuning.count > effects::MaxParameters)
                    return ZP_E_SETTINGS_STORAGE;
            return S_OK;
        }
        return ZP_E_SETTINGS_STORAGE;
    }
    header.revision = 1;
    DWORD size = sizeof(header.startup);
    unsigned saved{};
    status = Read(L"LastEffectId", RRF_RT_REG_DWORD, &saved, size);
    if (status == ERROR_SUCCESS)
        header.startup = saved;
    else if (!Missing(status))
        return ZP_E_SETTINGS_STORAGE;
    struct {
        unsigned n, d, limit;
    } out{};
    size = sizeof(out);
    status = Read(L"OutputDefaultsV2", RRF_RT_REG_BINARY, &out, size);
    if (Missing(status)) {
        struct {
            unsigned w, h;
            decltype(out) output;
        } old{};
        size = sizeof(old);
        status = Read(L"OutputDefaultsV1", RRF_RT_REG_BINARY, &old, size);
        if (status == ERROR_SUCCESS && size == sizeof(old))
            out = old.output;
    } else if (status == ERROR_SUCCESS && size != sizeof(out))
        return ZP_E_SETTINGS_STORAGE;
    if (!Missing(status) && status != ERROR_SUCCESS)
        return ZP_E_SETTINGS_STORAGE;
    if (ValidRate(out.n, out.d) && ValidLimit(out.limit)) {
        header.num = out.n;
        header.den = out.d;
        header.limit = out.limit;
        header.rateRevision = header.limitRevision = header.revision;
    }
    return S_OK;
}

HRESULT Store::Tuning(unsigned id, Entry& out) const {
    const auto* def = effects::Find(id);
    if (!def)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    Entry raw{};
    auto it =
        std::find_if(entries.begin(), entries.end(), [id](const Entry& e) { return e.tuning.id == id; });
    if (it != entries.end())
        raw = *it;
    else {
        wchar_t name[32];
        swprintf_s(name, L"EffectTuningV1-%08X", id);
        DWORD bytes = sizeof(raw.tuning);
        const auto status = Read(name, RRF_RT_REG_BINARY, &raw.tuning, bytes);
        if (!Missing(status) && status != ERROR_SUCCESS)
            return ZP_E_SETTINGS_STORAGE;
        if (status != ERROR_SUCCESS || bytes != sizeof(raw.tuning) || raw.tuning.id != id ||
            raw.tuning.count > effects::MaxParameters)
            raw.tuning = effects::Tuning{id};
        else
            std::fill_n(raw.valueRevisions, raw.tuning.count, uint64_t{1});
    }
    // A zero stamp means the value was never edited. Follow the current script default,
    // even if a prior quality-only edit saved this effect with an older catalog.
    for (unsigned i = 0; i < raw.tuning.count; ++i)
        if (!raw.valueRevisions[i])
            raw.tuning.controls[i].id = 0;
    // Remap both values and change stamps by parameter ID after a script reorders controls.
    const auto effective = effects::State(raw.tuning).Snapshot(0);
    out = {};
    out.qualityRevision = raw.qualityRevision;
    out.tuning = {id, effective.quality, def->parameterCount};
    for (unsigned i = 0; i < def->parameterCount; ++i) {
        const auto pid = def->parameters[i].id;
        out.tuning.controls[i] = {pid, effective.values[i]};
        for (unsigned j = 0; j < raw.tuning.count && j < effects::MaxParameters; ++j)
            if (raw.tuning.controls[j].id == pid)
                out.valueRevisions[i] = raw.valueRevisions[j];
    }
    return S_OK;
}
Startup LoadStartup() noexcept {
    effects::DiscoverScripts();
    try {
        Store store;
        Startup startup{};
        if (SUCCEEDED(store.Load())) {
            startup.header = store.header;
            Entry entry;
            const auto id = effects::Find(store.header.startup) ? store.header.startup : ZP_EFFECT_RIBBON;
            if (SUCCEEDED(store.Tuning(id, entry)))
                startup.tuning = entry.tuning;
        }
        return startup;
    } catch (...) {
        return {};
    }
}
HRESULT Commit(uint64_t expected, unsigned count, const ZPSettingsEdit* edits, ZPSettingsResult& result,
               const bool* autoResolution) {
    WriterLock lock;
    if (!lock.Take())
        return ZP_E_SETTINGS_STORAGE;
    Store store;
    HRESULT hr = store.Load();
    if (FAILED(hr))
        return hr;
    result = {sizeof(result), 1, store.header.revision};
    if (expected != result.revision)
        return ZP_E_EFFECT_STALE;
    if (expected == UINT64_MAX)
        return ZP_E_SETTINGS_STORAGE;
    std::set<std::tuple<unsigned, unsigned, unsigned>> seen;
    unsigned flags = 0, soleEffect = 0;
    bool multiple = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto& e = edits[i];
        if (!seen.emplace(e.field, e.field == ZP_SETTINGS_STARTUP ? 0u : e.effectId, e.parameterId).second)
            return E_INVALIDARG;
        unsigned changed{};
        hr = ApplyEdit(store, e, expected + 1, changed);
        if (FAILED(hr))
            return hr;
        if (!changed)
            continue;
        flags |= changed;
        if (e.effectId) {
            multiple |= soleEffect && soleEffect != e.effectId;
            soleEffect = e.effectId;
        }
    }
    // Only the property page edits this option. Host v1 commits leave it untouched.
    const bool changeAuto = autoResolution && store.header.disableAutoResolution != !*autoResolution;
    if (!flags && !changeAuto)
        return S_FALSE;
    if (changeAuto)
        store.header.disableAutoResolution = !*autoResolution;
    ++store.header.revision;
    store.header.lastRemoval = 0;
    hr = Save(store);
    if (SUCCEEDED(hr))
        result = {sizeof(result), 1, store.header.revision, flags, multiple ? 0u : soleEffect};
    return hr;
}
void Remember(unsigned id, unsigned onlyIfCurrent) noexcept {
    try {
        WriterLock lock;
        Store store;
        if (!lock.Take() || FAILED(store.Load()) || store.header.startup == id ||
            (onlyIfCurrent && store.header.startup != onlyIfCurrent) || store.header.revision == UINT64_MAX)
            return;
        store.header.lastRemoval = onlyIfCurrent;
        store.header.startup = id;
        store.header.startupRevision = 0;
        ++store.header.revision;
        Save(store);
    } catch (...) {
    }
}
} // namespace zp::prefs
