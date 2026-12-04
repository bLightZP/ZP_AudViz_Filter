#include "filter/Filter.h"
#include "effects/Scripts.h"
#include "effects/EffectLibrary.h"
namespace zp {
namespace {
constexpr wchar_t preferenceKey[] = L"Software\\Inmatrix\\ZPAudViz";
constexpr wchar_t lastEffect[] = L"LastEffectId";
// Serialize accepted selections across graphs in this DLL. Playback and
// rendering never acquire this mutex or perform preference I/O.
std::mutex selectionMutex;
bool RememberEffect(unsigned id) noexcept {
    return RegSetKeyValueW(HKEY_CURRENT_USER, preferenceKey, lastEffect, REG_DWORD, &id, sizeof(id)) == ERROR_SUCCESS;
}
void TuningName(unsigned id, wchar_t (&name)[32]) noexcept {
    swprintf_s(name, L"EffectTuningV1-%08X", id);
}
bool WriteTuning(const effects::Request& request) noexcept {
    const auto* definition = effects::Find(request.id);
    if (!definition) return false;
    effects::Tuning tuning{request.id, request.quality, definition->parameterCount};
    for (unsigned i = 0; i < tuning.count; ++i)
        tuning.controls[i] = {definition->parameters[i].id, request.values[i]};
    wchar_t name[32];
    TuningName(request.id, name);
    return RegSetKeyValueW(HKEY_CURRENT_USER, preferenceKey, name, REG_BINARY, &tuning, sizeof(tuning)) == ERROR_SUCCESS;
}
}
effects::Tuning ReadEffectTuning(unsigned id) noexcept {
    wchar_t name[32];
    TuningName(id, name);
    effects::Tuning tuning;
    DWORD bytes = sizeof(tuning);
    if (RegGetValueW(HKEY_CURRENT_USER, preferenceKey, name, RRF_RT_REG_BINARY, nullptr, &tuning, &bytes)
        == ERROR_SUCCESS && bytes == sizeof(tuning) && tuning.id == id)
        return tuning;
    return effects::Tuning{id};
}
effects::Tuning Filter::ReadRememberedEffect() noexcept {
    effects::DiscoverScripts();
    std::lock_guard<std::mutex> lock(selectionMutex);
    DWORD id = ZP_EFFECT_RIBBON, bytes = sizeof(id);
    if (RegGetValueW(HKEY_CURRENT_USER, preferenceKey, lastEffect, RRF_RT_REG_DWORD,
                     nullptr, &id, &bytes) != ERROR_SUCCESS)
        id = ZP_EFFECT_RIBBON;
    return ReadEffectTuning(id);
}
STDMETHODIMP Filter::AddLibraryEffect(LPCWSTR path, unsigned* id, LPWSTR error, unsigned capacity) {
    if (!path || !id || !error || !capacity) return E_INVALIDARG;
    *id = 0;
    try {
        const auto reason = effects::ImportEffect(path, *id);
        wcsncpy_s(error, capacity, reason.c_str(), _TRUNCATE);
        return reason.empty() ? S_OK : E_FAIL;
    } catch (...) { return E_OUTOFMEMORY; }
}
STDMETHODIMP Filter::RemoveLibraryEffect(unsigned id, LPWSTR error, unsigned capacity) {
    if (!error || !capacity) return E_INVALIDARG;
    try {
        const auto reason = effects::RemoveEffect(id);
        wcsncpy_s(error, capacity, reason.c_str(), _TRUNCATE);
        if (!reason.empty()) return E_FAIL;
        std::lock_guard<std::mutex> lock(selectionMutex);
        DWORD saved = 0, bytes = sizeof(saved);
        if (RegGetValueW(HKEY_CURRENT_USER, preferenceKey, lastEffect, RRF_RT_REG_DWORD, nullptr,
                         &saved, &bytes) == ERROR_SUCCESS && saved == id)
            RememberEffect(ZP_EFFECT_RIBBON);
        queueChanged_.notify_all();
        return S_OK;
    } catch (...) { return E_OUTOFMEMORY; }
}
STDMETHODIMP Filter::GetCatalog(ZPEffectCatalogInfo* info) {
    if (!info)
        return E_POINTER;
    if (info->size != sizeof(*info) || info->version != ZP_EFFECTS_VERSION)
        return E_INVALIDARG;
    effects::DiscoverScripts();
    *info = effects::CatalogInfo();
    return S_OK;
}
STDMETHODIMP Filter::GetEffect(std::uint32_t index, ZPEffectInfo* info, WCHAR* name, std::uint32_t capacity,
                               std::uint32_t* required) {
    if (!info)
        return E_POINTER;
    if (info->size != sizeof(*info) || info->version != ZP_EFFECTS_VERSION)
        return E_INVALIDARG;
    const auto* definition = effects::At(index);
    if (!definition)
        return E_INVALIDARG;
    const auto hr = effects::CopyName(definition->name, name, capacity, required);
    if (FAILED(hr))
        return hr;
    *info = {sizeof(*info),
             ZP_EFFECTS_VERSION,
             definition->id,
             definition->family,
             definition->flags,
             ZP_EFFECT_BALANCED,
             definition->parameterCount,
             definition->paletteParameter ? 3u : 0u,
             definition->revision,
             {}};
    return S_OK;
}
STDMETHODIMP Filter::GetParameter(std::uint32_t effectId, std::uint32_t index, ZPEffectParameterInfo* info,
                                  WCHAR* name, std::uint32_t capacity, std::uint32_t* required) {
    if (!info)
        return E_POINTER;
    if (info->size != sizeof(*info) || info->version != ZP_EFFECTS_VERSION)
        return E_INVALIDARG;
    const auto* definition = effects::Find(effectId);
    if (!definition)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    if (index >= definition->parameterCount)
        return E_INVALIDARG;
    const auto& p = definition->parameters[index];
    const auto hr = effects::CopyName(p.name, name, capacity, required);
    if (FAILED(hr))
        return hr;
    *info = {sizeof(*info), ZP_EFFECTS_VERSION, p.id,   p.type,    p.flags,     p.unit,
             p.minimum,     p.maximum,          p.step, p.initial, p.enumCount, 0};
    return S_OK;
}
STDMETHODIMP Filter::GetPalette(std::uint32_t effectId, std::uint32_t index, ZPEffectPaletteInfo* info,
                                WCHAR* name, std::uint32_t capacity, std::uint32_t* required) {
    if (!info)
        return E_POINTER;
    if (info->size != sizeof(*info) || info->version != ZP_EFFECTS_VERSION)
        return E_INVALIDARG;
    const auto* definition = effects::Find(effectId);
    if (!definition)
        return ZP_E_EFFECT_NOT_AVAILABLE;
    if (!definition->paletteParameter || index >= 3)
        return E_INVALIDARG;
    const auto hr = effects::CopyName(definition->palettes[index], name, capacity, required);
    if (FAILED(hr))
        return hr;
    *info = {sizeof(*info), ZP_EFFECTS_VERSION, index, definition->paletteParameter, {}};
    return S_OK;
}
STDMETHODIMP Filter::SelectEffect(const ZPEffectSelection* request, std::uint64_t* serial) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::mutex> lock(selectionMutex);
    const auto hr = effects_.Select(request, serial);
    if (SUCCEEDED(hr)) {
        queueChanged_.notify_all();
        // Restricted profiles can still select a scene for the current graph.
        RememberEffect(request->effectId);
    }
    return hr;
}
HRESULT Filter::ApplyPageEffect(const effects::Request& request, std::uint64_t expected) {
    std::lock_guard<std::mutex> lock(selectionMutex);
    std::uint64_t serial;
    const auto hr = effects_.Edit(request, expected, &serial);
    if (SUCCEEDED(hr)) {
        queueChanged_.notify_all();
        const bool saved = WriteTuning(request);
        if (!RememberEffect(request.id) || !saved) return S_FALSE;
    }
    return hr;
}
STDMETHODIMP Filter::SetParameters(const ZPEffectParameterBatch* batch, const ZPEffectParameterValue* values,
                                   std::uint64_t* serial) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    const auto hr = effects_.Set(batch, values, serial);
    if (SUCCEEDED(hr))
        queueChanged_.notify_all();
    return hr;
}
STDMETHODIMP Filter::GetParameters(std::uint32_t id, std::uint64_t* revision, ZPEffectParameterValue* values,
                                   std::uint32_t capacity, std::uint32_t* required) {
    return effects_.Values(id, revision, values, capacity, required);
}
STDMETHODIMP Filter::ResetDefaults(std::uint32_t id, std::uint64_t revision, std::uint64_t* serial) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    const auto hr = effects_.Defaults(id, revision, serial);
    if (SUCCEEDED(hr))
        queueChanged_.notify_all();
    return hr;
}
STDMETHODIMP Filter::GetEffectStatus(ZPEffectStatus* status) {
    return effects_.Status(status, ConfigurationSnapshot().seed);
}
} // namespace zp
