#pragma once
#include <windows.h>
#include <unknwn.h>
#include <cstdint>
#include <cstddef>

// ABI v1 layout/vtable frozen after software Stage E; release qualification pending.
inline constexpr GUID CLSID_ZPAudViz = {
    0xe8dcdf26, 0x7b71, 0x4275, {0xb4, 0xc7, 0x22, 0x84, 0x8d, 0x2b, 0xeb, 0x34}};
inline constexpr GUID IID_IZPAudVizControl = {
    0xf83b27f3, 0x3f35, 0x4d60, {0x86, 0x0d, 0xe5, 0xe5, 0xb2, 0x51, 0x2e, 0x73}};
inline constexpr GUID CLSID_ZPAudVizPropertyPage = {
    0x78309286, 0x3529, 0x4658, {0x81, 0x27, 0x77, 0x32, 0x63, 0xb3, 0x16, 0xc1}};
inline constexpr std::uint32_t ZP_ABI_VERSION = 1;
inline constexpr HRESULT ZP_S_RECONNECT_REQUIRED = MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x201);
inline constexpr HRESULT ZP_S_OPERATION_PENDING = MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x202);
inline constexpr std::uint32_t ZP_STATUS_LOCAL_CLOCK = 1;
inline constexpr std::uint32_t ZP_STATUS_PROTOTYPE = 2;
inline constexpr std::uint32_t ZP_STATUS_RESOLUTION_CAPPED = 4;
inline constexpr std::uint32_t ZP_STATUS_RECONNECT_REQUIRED = 8;
inline constexpr std::uint32_t ZP_STATUS_VIDEO_SUSPENDED = 16;
inline constexpr std::uint32_t ZP_STATUS_DEGRADED = 32;
inline constexpr std::uint32_t ZP_STATUS_AUDIO_FAULT = 64;
inline constexpr std::uint32_t ZP_STATUS_ESTIMATED_TIMING = 128;
inline constexpr std::uint32_t ZP_CAP_RESOLUTION_LIMIT = 1;
inline constexpr std::uint32_t ZP_CAP_AUDIO_ANALYSIS = 2;
inline constexpr std::uint32_t ZP_CAP_CPU_FALLBACK = 4;
inline constexpr std::uint32_t ZP_ANALYSIS_INACTIVE = 0;
inline constexpr std::uint32_t ZP_ANALYSIS_REAL = 1;
inline constexpr std::uint32_t ZP_ANALYSIS_UNSUPPORTED = 2;
inline constexpr std::uint32_t ZP_ANALYSIS_UNTIMED = 3;
inline constexpr std::uint32_t ZP_ANALYSIS_STARVED = 4;
inline constexpr std::uint32_t ZP_ANALYSIS_OVERLOADED = 5;
inline constexpr std::uint32_t ZP_RESOLUTION_1440P = 1440;
inline constexpr std::uint32_t ZP_RESOLUTION_4K = 2160;
#pragma pack(push, 8)
struct ZPAudVizCapabilities {
    std::uint32_t size, version, flags, maxWidth, maxHeight;
    std::uint32_t defaultResolutionLimit, maximumResolutionLimit, reserved;
};
struct ZPAudVizConfiguration {
    std::uint32_t size, version, width, height, viewportWidth, viewportHeight;
    std::uint32_t fpsNumerator, fpsDenominator, renderPolicy, resolutionLimit;
    std::uint64_t seed;
    std::uint32_t reserved[8];
};
struct ZPAudVizStatus {
    std::uint32_t size, version, state, renderMode;
    HRESULT lastVideoResult;
    std::uint32_t flags, width, height, fpsNumerator, fpsDenominator;
    std::uint64_t generated, delivered, dropped, audioSamples, audioBytes, readbackBusy;
    std::uint64_t readbackNanoseconds, copyNanoseconds, maxQueueDepth;
    std::uint32_t resolutionLimit;
    HRESULT lastAudioResult;
    std::uint32_t analysisMode, analysisDrops;
};
#pragma pack(pop)
static_assert(sizeof(ZPAudVizCapabilities) == 32);
static_assert(sizeof(ZPAudVizConfiguration) == 80 && offsetof(ZPAudVizConfiguration, seed) == 40);
static_assert(sizeof(ZPAudVizStatus) == 128 && offsetof(ZPAudVizStatus, generated) == 40);
static_assert(offsetof(ZPAudVizStatus, lastAudioResult) == 116 &&
              offsetof(ZPAudVizStatus, analysisMode) == 120 &&
              offsetof(ZPAudVizStatus, analysisDrops) == 124);

MIDL_INTERFACE("F83B27F3-3F35-4D60-860D-E5E5B2512E73") IZPAudVizControl : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetCapabilities(ZPAudVizCapabilities * value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetConfiguration(const ZPAudVizConfiguration* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetStatus(ZPAudVizStatus * value) = 0;
};
inline ZPAudVizConfiguration ZPAudVizDefaultConfiguration() noexcept {
    return {sizeof(ZPAudVizConfiguration),
            ZP_ABI_VERSION,
            1920,
            1080,
            1280,
            720,
            60,
            1,
            0,
            ZP_RESOLUTION_1440P,
            1,
            {}};
}
