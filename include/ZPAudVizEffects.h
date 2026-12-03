#pragma once
#include <windows.h>
#include <unknwn.h>
#include <cstdint>
#include <cstddef>

// Milestone 2 prototype; independent of the immutable IZPAudVizControl v1 ABI.
inline constexpr GUID IID_IZPAudVizEffects = {
    0x7a27654d, 0x1614, 0x454b, {0x80, 0x83, 0x1f, 0xd2, 0x63, 0x26, 0x48, 0x34}};
inline constexpr std::uint32_t ZP_EFFECTS_VERSION = 1;
inline constexpr std::uint32_t ZP_EFFECT_RIBBON = 1;
inline constexpr std::uint32_t ZP_EFFECT_LOW = 0, ZP_EFFECT_BALANCED = 1, ZP_EFFECT_HIGH = 2;
inline constexpr std::uint32_t ZP_EFFECT_FLOAT = 0, ZP_EFFECT_INTEGER = 1;
inline constexpr std::uint32_t ZP_EFFECT_STRUCTURAL = 1;
inline constexpr std::uint32_t ZP_EFFECT_READY = 1, ZP_EFFECT_STATEFUL = 2;
inline constexpr std::uint32_t ZP_EFFECT_SEED_CONFIGURATION = 0, ZP_EFFECT_SEED_KEEP = 1,
                               ZP_EFFECT_SEED_EXPLICIT = 2;
inline constexpr std::uint32_t ZP_EFFECT_TRANSITION_NONE = 0, ZP_EFFECT_TRANSITION_FROZEN_FADE = 1;
inline constexpr std::uint32_t ZP_EFFECT_PENDING = 1, ZP_EFFECT_CPU_FALLBACK = 2, ZP_EFFECT_INACTIVE = 4;
inline constexpr std::uint64_t ZP_EFFECT_ANY_REVISION = UINT64_MAX;
inline constexpr HRESULT ZP_E_EFFECT_NOT_AVAILABLE = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x221);
inline constexpr HRESULT ZP_E_EFFECT_STALE =
    MAKE_HRESULT(SEVERITY_ERROR, FACILITY_WIN32, ERROR_REVISION_MISMATCH);
#pragma pack(push, 8)
struct ZPEffectCatalogInfo {
    std::uint32_t size, version, count, revision, reserved[4];
};
struct ZPEffectInfo {
    std::uint32_t size, version, id, family, flags, defaultQuality, parameterCount, paletteCount;
    std::uint32_t revision, reserved[3];
};
struct ZPEffectParameterInfo {
    std::uint32_t size, version, id, type, flags, unit;
    float minimum, maximum, step, defaultValue;
    std::uint32_t enumCount, reserved;
};
struct ZPEffectPaletteInfo {
    std::uint32_t size, version, id, parameterId, reserved[4];
};
struct ZPEffectSelection {
    std::uint32_t size, version, effectId, quality, transitionMilliseconds, seedPolicy, reserved[2];
    std::uint64_t seed, expectedRevision;
};
struct ZPEffectParameterValue {
    std::uint32_t id, reserved;
    float value;
    std::uint32_t reserved2;
};
struct ZPEffectParameterBatch {
    std::uint32_t size, version, effectId, count;
    std::uint64_t expectedRevision;
    std::uint32_t reserved[2];
};
struct ZPEffectStatus {
    std::uint32_t size, version, requestedId, activeId, pendingId, requestedQuality, effectiveQuality;
    std::uint32_t transitionMode, flags;
    HRESULT lastResult;
    float transitionProgress;
    std::uint32_t reserved0;
    std::uint64_t requestedSerial, completedSerial, revision, seed;
    std::int64_t appliedTime;
    std::uint32_t reserved[2];
};
#pragma pack(pop)
static_assert(sizeof(ZPEffectCatalogInfo) == 32 && sizeof(ZPEffectInfo) == 48);
static_assert(sizeof(ZPEffectParameterInfo) == 48 && sizeof(ZPEffectPaletteInfo) == 32);
static_assert(sizeof(ZPEffectSelection) == 48 && offsetof(ZPEffectSelection, seed) == 32);
static_assert(sizeof(ZPEffectParameterValue) == 16 && sizeof(ZPEffectParameterBatch) == 32);
static_assert(sizeof(ZPEffectStatus) == 96 && offsetof(ZPEffectStatus, requestedSerial) == 48 &&
              offsetof(ZPEffectStatus, appliedTime) == 80);

MIDL_INTERFACE("7A27654D-1614-454B-8083-1FD263264834") IZPAudVizEffects : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetCatalog(ZPEffectCatalogInfo * info) = 0;
    // UTF-16 capacities/required lengths include the terminator. No state change
    // on error. A zero-capacity query returns ERROR_INSUFFICIENT_BUFFER + length.
    virtual HRESULT STDMETHODCALLTYPE GetEffect(std::uint32_t index, ZPEffectInfo* info, WCHAR* name,
                                                std::uint32_t capacity, std::uint32_t* required) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParameter(std::uint32_t effectId, std::uint32_t index,
                                                   ZPEffectParameterInfo* info, WCHAR* name,
                                                   std::uint32_t capacity, std::uint32_t* required) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPalette(std::uint32_t effectId, std::uint32_t index,
                                                 ZPEffectPaletteInfo* info, WCHAR* name,
                                                 std::uint32_t capacity, std::uint32_t* required) = 0;
    virtual HRESULT STDMETHODCALLTYPE SelectEffect(const ZPEffectSelection* request,
                                                   std::uint64_t* serial) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetParameters(
        const ZPEffectParameterBatch* batch, const ZPEffectParameterValue* values, std::uint64_t* serial) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParameters(std::uint32_t effectId, std::uint64_t* revision,
                                                    ZPEffectParameterValue* values, std::uint32_t capacity,
                                                    std::uint32_t* required) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDefaults(std::uint32_t effectId, std::uint64_t expectedRevision,
                                                    std::uint64_t* serial) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetEffectStatus(ZPEffectStatus * status) = 0;
};
