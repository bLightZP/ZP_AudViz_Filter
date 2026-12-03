#pragma once
#include "ZPAudVizAbi.h"

// Milestone 2 prototype; independent of the immutable IZPAudVizControl v1 ABI.
ZPAUDVIZ_CONSTANT GUID IID_IZPAudVizEffects = {
    0x7a27654d, 0x1614, 0x454b, {0x80, 0x83, 0x1f, 0xd2, 0x63, 0x26, 0x48, 0x34}};
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECTS_VERSION = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_RIBBON = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_LOW = 0, ZP_EFFECT_BALANCED = 1, ZP_EFFECT_HIGH = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_FLOAT = 0, ZP_EFFECT_INTEGER = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_STRUCTURAL = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_READY = 1, ZP_EFFECT_STATEFUL = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_SEED_CONFIGURATION = 0, ZP_EFFECT_SEED_KEEP = 1,
                               ZP_EFFECT_SEED_EXPLICIT = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_TRANSITION_NONE = 0, ZP_EFFECT_TRANSITION_FROZEN_FADE = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_EFFECT_PENDING = 1, ZP_EFFECT_CPU_FALLBACK = 2, ZP_EFFECT_INACTIVE = 4;
ZPAUDVIZ_CONSTANT uint64_t ZP_EFFECT_ANY_REVISION = UINT64_MAX;
ZPAUDVIZ_CONSTANT HRESULT ZP_E_EFFECT_NOT_AVAILABLE = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x221);
ZPAUDVIZ_CONSTANT HRESULT ZP_E_EFFECT_STALE =
    MAKE_HRESULT(SEVERITY_ERROR, FACILITY_WIN32, ERROR_REVISION_MISMATCH);
#pragma pack(push, 8)
typedef struct ZPEffectCatalogInfo {
    uint32_t size, version, count, revision, reserved[4];
} ZPEffectCatalogInfo;
typedef struct ZPEffectInfo {
    uint32_t size, version, id, family, flags, defaultQuality, parameterCount, paletteCount;
    uint32_t revision, reserved[3];
} ZPEffectInfo;
typedef struct ZPEffectParameterInfo {
    uint32_t size, version, id, type, flags, unit;
    float minimum, maximum, step, defaultValue;
    uint32_t enumCount, reserved;
} ZPEffectParameterInfo;
typedef struct ZPEffectPaletteInfo {
    uint32_t size, version, id, parameterId, reserved[4];
} ZPEffectPaletteInfo;
typedef struct ZPEffectSelection {
    uint32_t size, version, effectId, quality, transitionMilliseconds, seedPolicy, reserved[2];
    uint64_t seed, expectedRevision;
} ZPEffectSelection;
typedef struct ZPEffectParameterValue {
    uint32_t id, reserved;
    float value;
    uint32_t reserved2;
} ZPEffectParameterValue;
typedef struct ZPEffectParameterBatch {
    uint32_t size, version, effectId, count;
    uint64_t expectedRevision;
    uint32_t reserved[2];
} ZPEffectParameterBatch;
typedef struct ZPEffectStatus {
    uint32_t size, version, requestedId, activeId, pendingId, requestedQuality, effectiveQuality;
    uint32_t transitionMode, flags;
    HRESULT lastResult;
    float transitionProgress;
    uint32_t reserved0;
    uint64_t requestedSerial, completedSerial, revision, seed;
    int64_t appliedTime;
    uint32_t reserved[2];
} ZPEffectStatus;
#pragma pack(pop)
ZPAUDVIZ_ASSERT(sizeof(ZPEffectCatalogInfo) == 32 && sizeof(ZPEffectInfo) == 48);
ZPAUDVIZ_ASSERT(sizeof(ZPEffectParameterInfo) == 48 && sizeof(ZPEffectPaletteInfo) == 32);
ZPAUDVIZ_ASSERT(sizeof(ZPEffectSelection) == 48 && offsetof(ZPEffectSelection, seed) == 32);
ZPAUDVIZ_ASSERT(sizeof(ZPEffectParameterValue) == 16 && sizeof(ZPEffectParameterBatch) == 32);
ZPAUDVIZ_ASSERT(sizeof(ZPEffectStatus) == 96 && offsetof(ZPEffectStatus, requestedSerial) == 48 &&
              offsetof(ZPEffectStatus, appliedTime) == 80);

#pragma push_macro("INTERFACE")
#undef INTERFACE
#define INTERFACE IZPAudVizEffects
DECLARE_INTERFACE_IID_(IZPAudVizEffects, IUnknown, "7A27654D-1614-454B-8083-1FD263264834") {
    BEGIN_INTERFACE
#if !defined(__cplusplus) || defined(CINTERFACE)
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void** object) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
#endif
    STDMETHOD(GetCatalog)(THIS_ ZPEffectCatalogInfo* info) PURE;
    // UTF-16 capacities/required lengths include the terminator. No state change
    // on error. A zero-capacity query returns ERROR_INSUFFICIENT_BUFFER + length.
    STDMETHOD(GetEffect)(THIS_ uint32_t index, ZPEffectInfo* info, WCHAR* name,
                        uint32_t capacity, uint32_t* required) PURE;
    STDMETHOD(GetParameter)(THIS_ uint32_t effectId, uint32_t index, ZPEffectParameterInfo* info,
                           WCHAR* name, uint32_t capacity, uint32_t* required) PURE;
    STDMETHOD(GetPalette)(THIS_ uint32_t effectId, uint32_t index, ZPEffectPaletteInfo* info,
                         WCHAR* name, uint32_t capacity, uint32_t* required) PURE;
    STDMETHOD(SelectEffect)(THIS_ const ZPEffectSelection* request, uint64_t* serial) PURE;
    STDMETHOD(SetParameters)(THIS_ const ZPEffectParameterBatch* batch,
                            const ZPEffectParameterValue* values, uint64_t* serial) PURE;
    STDMETHOD(GetParameters)(THIS_ uint32_t effectId, uint64_t* revision, ZPEffectParameterValue* values,
                            uint32_t capacity, uint32_t* required) PURE;
    STDMETHOD(ResetDefaults)(THIS_ uint32_t effectId, uint64_t expectedRevision, uint64_t* serial) PURE;
    STDMETHOD(GetEffectStatus)(THIS_ ZPEffectStatus* status) PURE;
    END_INTERFACE
};
#pragma pop_macro("INTERFACE")
