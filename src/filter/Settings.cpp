#include "filter/Filter.h"
#include "filter/EffectManager.h"
#include "effects/Scripts.h"

namespace zp {
namespace {
template <class T> HRESULT CheckOutput(T* out) {
    if (!out)
        return E_POINTER;
    if (out->size != sizeof(T) || out->version != ZP_SETTINGS_VERSION)
        return E_INVALIDARG;
    *out = {sizeof(T), ZP_SETTINGS_VERSION};
    return S_OK;
}
unsigned AvailableStartup(const prefs::Header& saved) {
    return effects::Find(saved.startup) ? saved.startup : ZP_EFFECT_RIBBON;
}
} // namespace
STDMETHODIMP Filter::ReadSettings(uint32_t id, ZPSettingsSnapshot* out) try {
    HRESULT hr = CheckOutput(out);
    if (FAILED(hr))
        return hr;
    effects::DiscoverScripts();
    prefs::Store store;
    if (FAILED(hr = store.Load()))
        return hr;
    const auto& h = store.header;
    const unsigned startup = AvailableStartup(h);
    if (!id)
        id = startup;
    prefs::Entry entry;
    if (FAILED(hr = store.Tuning(id, entry)))
        return hr;
    const auto* def = effects::Find(id);
    if (!def)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    *out = {sizeof(*out),
            1,
            h.revision,
            startup,
            h.limit,
            h.num,
            h.den,
            id,
            entry.tuning.quality,
            def->family != 9 ? unsigned(ZP_SETTINGS_QUALITY_EDITABLE) : 0u,
            entry.tuning.count};
    for (unsigned i = 0; i < out->count; ++i)
        out->values[i] = {entry.tuning.controls[i].id, 0, entry.tuning.controls[i].value, 0};
    return S_OK;
} catch (...) {
    return E_OUTOFMEMORY;
}

STDMETHODIMP Filter::CommitSettings(uint64_t expected, uint32_t count, const ZPSettingsEdit* edits,
                                    ZPSettingsResult* out) try {
    HRESULT hr = CheckOutput(out);
    if (FAILED(hr))
        return hr;
    if (count && !edits)
        return E_POINTER;
    if (count > 65536)
        return E_INVALIDARG;
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    effects::DiscoverScripts();
    return prefs::Commit(expected, count, edits, *out);
} catch (...) {
    return E_OUTOFMEMORY;
}

HRESULT Filter::Refresh(const prefs::Store& store, ZPSettingsResult& result) {
    const auto& h = store.header;
    auto current = effects_.Snapshot(ConfigurationSnapshot().seed); // Also resolves a removed active effect.
    const auto after = appliedSettingsRevision_;
    const bool select = h.startupRevision > after;
    const unsigned id = select ? AvailableStartup(h) : current.id;
    prefs::Entry saved;
    HRESULT hr = store.Tuning(id, saved);
    if (FAILED(hr))
        return hr;
    auto candidate = current;
    unsigned flags = 0;
    if (select) {
        candidate.id = id;
        flags |= ZP_SETTINGS_STARTUP;
    }
    if (select || saved.qualityRevision > after) {
        candidate.quality = saved.tuning.quality;
        if (candidate.quality != current.quality)
            flags |= ZP_SETTINGS_QUALITY;
    }
    for (unsigned i = 0; i < saved.tuning.count; ++i) {
        if (select || saved.valueRevisions[i] > after) {
            candidate.values[i] = saved.tuning.controls[i].value;
            if (candidate.values[i] != current.values[i])
                flags |= ZP_SETTINGS_PARAMETER;
        }
    }
    if (candidate.id != current.id || candidate.quality != current.quality ||
        candidate.values != current.values) {
        uint64_t serial;
        hr = effects_.Edit(candidate, current.serial, &serial);
        if (FAILED(hr))
            return hr;
        queueChanged_.notify_all();
    }
    auto output = requestedConfiguration_;
    if (h.limitRevision > after && output.resolutionLimit != h.limit) {
        output.resolutionLimit = h.limit;
        flags |= ZP_SETTINGS_LIMIT;
    }
    if (h.rateRevision > after && (output.fpsNumerator != h.num || output.fpsDenominator != h.den)) {
        output.fpsNumerator = h.num;
        output.fpsDenominator = h.den;
        flags |= ZP_SETTINGS_RATE;
    }
    if (flags & (ZP_SETTINGS_LIMIT | ZP_SETTINGS_RATE)) {
        hr = ConfigureOutput(output);
        if (FAILED(hr))
            return hr;
        auto expected = StartupOutput::Host;
        startupOutput_.compare_exchange_strong(expected, StartupOutput::Saved);
    }
    const bool automatic = !h.disableAutoResolution;
    const bool automaticChanged = autoResolution_.exchange(automatic) != automatic;
    appliedSettingsRevision_ = h.revision;
    result = {sizeof(result), 1, h.revision, flags, id};
    if (pendingConfigurationValid_) {
        result.flags |= ZP_SETTINGS_RECONNECT;
        return ZP_S_RECONNECT_REQUIRED;
    }
    return flags || automaticChanged ? S_OK : S_FALSE;
}
STDMETHODIMP Filter::RefreshSettings(ZPSettingsResult* out) try {
    HRESULT hr = CheckOutput(out);
    if (FAILED(hr))
        return hr;
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> lock(controlMutex);
    effects::DiscoverScripts();
    prefs::Store store;
    if (FAILED(hr = store.Load()))
        return hr;
    return Refresh(store, *out);
} catch (...) {
    return E_OUTOFMEMORY;
}
STDMETHODIMP Filter::ManageEffects(HWND owner, uint32_t staged, ZPSettingsResult* out) try {
    HRESULT hr = CheckOutput(out);
    if (FAILED(hr))
        return hr;
    DWORD pid{};
    if (!owner || !GetWindowThreadProcessId(owner, &pid) || pid != GetCurrentProcessId())
        return E_INVALIDARG;
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    ZPSettingsSnapshot before{sizeof(before), 1};
    if (FAILED(hr = ReadSettings(0, &before)))
        return hr;
    if (!staged)
        staged = before.startupId;
    EffectManager manager{this, this, before.startupId, staged};
    if (manager.Open(owner) == -1)
        return E_FAIL;
    // Library changes are immediate even if the caller subsequently cancels its draft.
    out->flags = manager.changed ? ZP_SETTINGS_LIBRARY : 0;
    effects::DiscoverScripts();
    out->effectId = effects::Find(staged) ? staged : ZP_EFFECT_RIBBON;
    prefs::Store store;
    if (FAILED(hr = store.Load()))
        return hr;
    out->revision = store.header.revision;
    return manager.changed ? S_OK : S_FALSE;
} catch (...) {
    return E_OUTOFMEMORY;
}

STDMETHODIMP Filter::ReadPageSettings(PageSettings* settings) try {
    if (!settings)
        return E_POINTER;
    std::lock_guard<std::recursive_mutex> lock(controlMutex);
    effects::DiscoverScripts();
    prefs::Store store;
    HRESULT hr = store.Load();
    if (FAILED(hr))
        return hr;
    ZPSettingsResult result{};
    if (FAILED(hr = Refresh(store, result)))
        return hr;
    settings->output = requestedConfiguration_;
    settings->autoResolution = autoResolution_;
    settings->effect = effects_.Snapshot(ConfigurationSnapshot().seed);
    settings->reconnect = pendingConfigurationValid_;
    settings->revision = store.header.revision;
    settings->lastRemoval = store.header.lastRemoval;
    return S_OK;
} catch (...) {
    return E_OUTOFMEMORY;
}

STDMETHODIMP Filter::ApplyPageSettings(const PageSettings& base, const PageSettings& draft) try {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> lock(controlMutex);
    const auto& before = base.output;
    const auto& after = draft.output;
    auto output = requestedConfiguration_;
    std::vector<ZPSettingsEdit> edits;
    const bool limit = before.resolutionLimit != after.resolutionLimit;
    const bool rate =
        before.fpsNumerator != after.fpsNumerator || before.fpsDenominator != after.fpsDenominator;
    if (limit) {
        if (output.resolutionLimit != before.resolutionLimit)
            return ZP_E_EFFECT_STALE;
        output.resolutionLimit = after.resolutionLimit;
        edits.push_back({ZP_SETTINGS_LIMIT, 0, 0, after.resolutionLimit});
    }
    if (rate) {
        if (output.fpsNumerator != before.fpsNumerator || output.fpsDenominator != before.fpsDenominator)
            return ZP_E_EFFECT_STALE;
        output.fpsNumerator = after.fpsNumerator;
        output.fpsDenominator = after.fpsDenominator;
        edits.push_back({ZP_SETTINGS_RATE, 0, 0, after.fpsNumerator, after.fpsDenominator});
    }
    auto original = base.effect;
    const auto& effect = draft.effect;
    const bool select = effect.id != original.id;
    if (select) {
        edits.push_back({ZP_SETTINGS_STARTUP, effect.id});
        prefs::Store store;
        prefs::Entry tuning;
        HRESULT hr = store.Load();
        if (FAILED(hr) || FAILED(hr = store.Tuning(effect.id, tuning)))
            return hr;
        original = effects::State(tuning.tuning).Snapshot(0);
    }
    const auto* def = effects::Find(effect.id);
    if (!def)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    if (effect.quality != original.quality)
        edits.push_back({ZP_SETTINGS_QUALITY, effect.id, 0, effect.quality});
    for (unsigned i = 0; i < def->parameterCount; ++i)
        if (effect.values[i] != original.values[i])
            edits.push_back(
                {ZP_SETTINGS_PARAMETER, effect.id, def->parameters[i].id, 0, 0, effect.values[i]});
    const bool tune = select || effect.quality != original.quality || effect.values != original.values;
    if (tune && effects_.Snapshot(0).serial != base.effect.serial)
        return ZP_E_EFFECT_STALE;
    ZPSettingsResult result{sizeof(result), 1};
    effects::DiscoverScripts();
    HRESULT hr = prefs::Commit(base.revision, static_cast<unsigned>(edits.size()), edits.data(), result,
                               base.autoResolution == draft.autoResolution ? nullptr : &draft.autoResolution);
    if (FAILED(hr))
        return hr;
    if (tune) {
        uint64_t serial;
        hr = effects_.Edit(effect, base.effect.serial, &serial);
        if (FAILED(hr))
            return hr;
        queueChanged_.notify_all();
    }
    autoResolution_ = draft.autoResolution;
    appliedSettingsRevision_ = result.revision;
    if (!limit && !rate)
        return S_OK;
    auto expected = StartupOutput::Host;
    startupOutput_.compare_exchange_strong(expected, StartupOutput::Saved);
    return ConfigureOutput(output);
} catch (...) {
    return E_OUTOFMEMORY;
}
} // namespace zp
