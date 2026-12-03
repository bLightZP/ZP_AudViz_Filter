#pragma once
#include <unknwn.h>
#include <cstdint>
// Internal to the separately built fault-test DLL; absent from production DLLs.
inline constexpr GUID IID_IZPAudVizTestControl = {
    0x3801a0a4, 0xd7e1, 0x40c1, {0x8a, 0x48, 0xbb, 0x21, 0x4d, 0x94, 0x25, 0x67}};
MIDL_INTERFACE("3801A0A4-D7E1-40C1-8A48-BB214D942567") IZPAudVizTestControl : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE InjectFault(std::uint32_t kind) = 0;
    virtual HRESULT STDMETHODCALLTYPE ProbeAnalysis(std::int64_t time, std::uint32_t* mode,
                                                    std::int64_t* analyzedThrough, float* rms) = 0;
    virtual HRESULT STDMETHODCALLTYPE ProbeTiming(std::int64_t* time, std::int64_t* endpoint,
                                                  std::uint64_t* epoch) = 0;
};
