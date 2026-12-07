#pragma once
#include "ZPAudVizEffects.h"

ZPAUDVIZ_CONSTANT GUID IID_IZPAudVizSettings = {
    0x51b83d31, 0xab06, 0x47fd, {0xab,0xd7,0x99,0x73,0x9f,0x92,0x75,0x39}};
enum {
    ZP_SETTINGS_VERSION = 1, ZP_SETTINGS_MAX_VALUES = 8,
    ZP_SETTINGS_STARTUP = 1, ZP_SETTINGS_LIMIT = 2, ZP_SETTINGS_RATE = 4,
    ZP_SETTINGS_QUALITY = 8, ZP_SETTINGS_PARAMETER = 16,
    ZP_SETTINGS_LIBRARY = 32, ZP_SETTINGS_RECONNECT = 64,
    ZP_SETTINGS_QUALITY_EDITABLE = 1
};
ZPAUDVIZ_CONSTANT HRESULT ZP_E_SETTINGS_STORAGE = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x228);
#pragma pack(push, 8)
typedef struct ZPSettingsSnapshot {
    uint32_t size, version;
    uint64_t revision;
    uint32_t startupId, resolutionLimit, fpsNumerator, fpsDenominator;
    uint32_t effectId, quality, flags, count;
    ZPEffectParameterValue values[ZP_SETTINGS_MAX_VALUES];
} ZPSettingsSnapshot;
typedef struct ZPSettingsEdit {
    uint32_t field, effectId, parameterId, first, second;
    float value;
} ZPSettingsEdit;
typedef struct ZPSettingsResult {
    uint32_t size, version;
    uint64_t revision;
    uint32_t flags, effectId;
} ZPSettingsResult;
#pragma pack(pop)
ZPAUDVIZ_ASSERT(sizeof(ZPSettingsSnapshot) == 176 && offsetof(ZPSettingsSnapshot, values) == 48);
ZPAUDVIZ_ASSERT(sizeof(ZPSettingsEdit) == 24 && sizeof(ZPSettingsResult) == 24);

#pragma push_macro("INTERFACE")
#undef INTERFACE
#define INTERFACE IZPAudVizSettings
DECLARE_INTERFACE_IID_(IZPAudVizSettings, IUnknown, "51B83D31-AB06-47FD-ABD7-99739F927539") {
    BEGIN_INTERFACE
#if !defined(__cplusplus) || defined(CINTERFACE)
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void** object) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
#endif
    STDMETHOD(ReadSettings)(THIS_ uint32_t effectId, ZPSettingsSnapshot* snapshot) PURE;
    STDMETHOD(CommitSettings)(THIS_ uint64_t expectedRevision, uint32_t count, const ZPSettingsEdit* edits,
                              ZPSettingsResult* result) PURE;
    STDMETHOD(RefreshSettings)(THIS_ ZPSettingsResult* result) PURE;
    STDMETHOD(ManageEffects)(THIS_ HWND owner, uint32_t stagedId, ZPSettingsResult* result) PURE;
    END_INTERFACE
};
#pragma pop_macro("INTERFACE")
