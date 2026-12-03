#pragma once
#include "ZPAudVizAbi.h"

// ABI v1 layout/vtable frozen after software Stage E; release qualification pending.
ZPAUDVIZ_CONSTANT GUID CLSID_ZPAudViz = {
    0xe8dcdf26, 0x7b71, 0x4275, {0xb4, 0xc7, 0x22, 0x84, 0x8d, 0x2b, 0xeb, 0x34}};
ZPAUDVIZ_CONSTANT GUID IID_IZPAudVizControl = {
    0xf83b27f3, 0x3f35, 0x4d60, {0x86, 0x0d, 0xe5, 0xe5, 0xb2, 0x51, 0x2e, 0x73}};
ZPAUDVIZ_CONSTANT GUID IID_IZPAudVizViewport = {
    0x52898ec9, 0x78d7, 0x4b5b, {0xa4, 0x44, 0xd2, 0xfb, 0x17, 0x15, 0x6f, 0x9f}};
ZPAUDVIZ_CONSTANT GUID CLSID_ZPAudVizPropertyPage = {
    0x78309286, 0x3529, 0x4658, {0x81, 0x27, 0x77, 0x32, 0x63, 0xb3, 0x16, 0xc1}};
ZPAUDVIZ_CONSTANT uint32_t ZP_ABI_VERSION = 1;
ZPAUDVIZ_CONSTANT HRESULT ZP_S_RECONNECT_REQUIRED = MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x201);
ZPAUDVIZ_CONSTANT HRESULT ZP_S_OPERATION_PENDING = MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x202);
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_LOCAL_CLOCK = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_PROTOTYPE = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_RESOLUTION_CAPPED = 4;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_RECONNECT_REQUIRED = 8;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_VIDEO_SUSPENDED = 16;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_DEGRADED = 32;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_AUDIO_FAULT = 64;
ZPAUDVIZ_CONSTANT uint32_t ZP_STATUS_ESTIMATED_TIMING = 128;
ZPAUDVIZ_CONSTANT uint32_t ZP_CAP_RESOLUTION_LIMIT = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_CAP_AUDIO_ANALYSIS = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_CAP_CPU_FALLBACK = 4;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_INACTIVE = 0;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_REAL = 1;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_UNSUPPORTED = 2;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_UNTIMED = 3;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_STARVED = 4;
ZPAUDVIZ_CONSTANT uint32_t ZP_ANALYSIS_OVERLOADED = 5;
ZPAUDVIZ_CONSTANT uint32_t ZP_RESOLUTION_1440P = 1440;
ZPAUDVIZ_CONSTANT uint32_t ZP_RESOLUTION_4K = 2160;
#pragma pack(push, 8)
typedef struct ZPAudVizCapabilities {
    uint32_t size, version, flags, maxWidth, maxHeight;
    uint32_t defaultResolutionLimit, maximumResolutionLimit, reserved;
} ZPAudVizCapabilities;
typedef struct ZPAudVizConfiguration {
    uint32_t size, version, width, height, viewportWidth, viewportHeight;
    uint32_t fpsNumerator, fpsDenominator, renderPolicy, resolutionLimit;
    uint64_t seed;
    uint32_t reserved[8];
} ZPAudVizConfiguration;
typedef struct ZPAudVizStatus {
    uint32_t size, version, state, renderMode;
    HRESULT lastVideoResult;
    uint32_t flags, width, height, fpsNumerator, fpsDenominator;
    uint64_t generated, delivered, dropped, audioSamples, audioBytes, readbackBusy;
    uint64_t readbackNanoseconds, copyNanoseconds, maxQueueDepth;
    uint32_t resolutionLimit;
    HRESULT lastAudioResult;
    uint32_t analysisMode, analysisDrops;
} ZPAudVizStatus;
#pragma pack(pop)
ZPAUDVIZ_ASSERT(sizeof(ZPAudVizCapabilities) == 32);
ZPAUDVIZ_ASSERT(sizeof(ZPAudVizConfiguration) == 80 && offsetof(ZPAudVizConfiguration, seed) == 40);
ZPAUDVIZ_ASSERT(sizeof(ZPAudVizStatus) == 128 && offsetof(ZPAudVizStatus, generated) == 40);
ZPAUDVIZ_ASSERT(offsetof(ZPAudVizStatus, lastAudioResult) == 116 &&
              offsetof(ZPAudVizStatus, analysisMode) == 120 &&
              offsetof(ZPAudVizStatus, analysisDrops) == 124);

#pragma push_macro("INTERFACE")
#undef INTERFACE
#define INTERFACE IZPAudVizControl
DECLARE_INTERFACE_IID_(IZPAudVizControl, IUnknown, "F83B27F3-3F35-4D60-860D-E5E5B2512E73") {
    BEGIN_INTERFACE
#if !defined(__cplusplus) || defined(CINTERFACE)
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void** object) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
#endif
    STDMETHOD(GetCapabilities)(THIS_ ZPAudVizCapabilities* value) PURE;
    STDMETHOD(SetConfiguration)(THIS_ const ZPAudVizConfiguration* value) PURE;
    STDMETHOD(GetStatus)(THIS_ ZPAudVizStatus* value) PURE;
    END_INTERFACE
};
#undef INTERFACE
#define INTERFACE IZPAudVizViewport
DECLARE_INTERFACE_IID_(IZPAudVizViewport, IUnknown, "52898EC9-78D7-4B5B-A444-D2FB17156F9F") {
    BEGIN_INTERFACE
#if !defined(__cplusplus) || defined(CINTERFACE)
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void** object) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
#endif
    // Physical destination pixels. Either zero means hidden/minimized.
    STDMETHOD(SetViewportSize)(THIS_ uint32_t width, uint32_t height) PURE;
    END_INTERFACE
};
#pragma pop_macro("INTERFACE")
#ifdef __cplusplus
inline ZPAudVizConfiguration ZPAudVizDefaultConfiguration() noexcept {
#else
static inline ZPAudVizConfiguration ZPAudVizDefaultConfiguration(void) {
#endif
    ZPAudVizConfiguration value = {sizeof(ZPAudVizConfiguration), ZP_ABI_VERSION, 1920, 1080, 1280, 720,
                                   60, 1, 0, ZP_RESOLUTION_1440P, 1, {0}};
    return value;
}
