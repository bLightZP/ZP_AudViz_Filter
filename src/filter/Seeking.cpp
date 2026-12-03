#include "filter/Filter.h"

namespace zp {
using Microsoft::WRL::ComPtr;
STDMETHODIMP AudioOutput::NonDelegatingQueryInterface(REFIID iid, void** result) {
    if (!result)
        return E_POINTER;
    if (iid == IID_IMediaSeeking)
        return GetInterface(static_cast<IMediaSeeking*>(this), result);
    return CBaseOutputPin::NonDelegatingQueryInterface(iid, result);
}
HRESULT AudioOutput::SeekingTarget(IMediaSeeking** target) noexcept {
    if (!target)
        return E_POINTER;
    *target = nullptr;
    ComPtr<IPin> upstream;
    const auto hr = owner_->input.ConnectedTo(&upstream);
    // ConnectedTo retains the peer under the pin lock. No filter/pin lock is
    // held during upstream QI/calls; a concurrent detach cannot free this peer.
    return FAILED(hr) ? hr : upstream->QueryInterface(IID_PPV_ARGS(target));
}
#define FORWARD_SEEK(method, signature, arguments)                                                           \
    STDMETHODIMP AudioOutput::method signature {                                                             \
        ComPtr<IMediaSeeking> upstream;                                                                      \
        const auto hr = SeekingTarget(&upstream);                                                            \
        return FAILED(hr) ? hr : upstream->method arguments;                                                 \
    }
STDMETHODIMP AudioOutput::GetCapabilities(DWORD* value) {
    if (!value)
        return E_POINTER;
    *value = 0;
    ComPtr<IMediaSeeking> upstream;
    const auto hr = SeekingTarget(&upstream);
    return FAILED(hr) ? hr : upstream->GetCapabilities(value);
}
FORWARD_SEEK(CheckCapabilities, (DWORD * value), (value))
FORWARD_SEEK(IsFormatSupported, (const GUID* format), (format))
FORWARD_SEEK(QueryPreferredFormat, (GUID * format), (format))
FORWARD_SEEK(GetTimeFormat, (GUID * format), (format))
FORWARD_SEEK(IsUsingTimeFormat, (const GUID* format), (format))
FORWARD_SEEK(SetTimeFormat, (const GUID* format), (format))
FORWARD_SEEK(GetDuration, (LONGLONG * value), (value))
FORWARD_SEEK(GetStopPosition, (LONGLONG * value), (value))
FORWARD_SEEK(GetCurrentPosition, (LONGLONG * value), (value))
FORWARD_SEEK(ConvertTimeFormat,
             (LONGLONG * target, const GUID* targetFormat, LONGLONG source, const GUID* sourceFormat),
             (target, targetFormat, source, sourceFormat))
STDMETHODIMP AudioOutput::SetPositions(LONGLONG* current, DWORD currentFlags, LONGLONG* stop,
                                       DWORD stopFlags) {
    if (owner_->Reentrant())
        return VFW_E_WRONG_STATE;
    ComPtr<IMediaSeeking> upstream;
    const auto hr = SeekingTarget(&upstream);
    return FAILED(hr) ? hr : upstream->SetPositions(current, currentFlags, stop, stopFlags);
}
FORWARD_SEEK(GetPositions, (LONGLONG * current, LONGLONG* stop), (current, stop))
FORWARD_SEEK(GetAvailable, (LONGLONG * earliest, LONGLONG* latest), (earliest, latest))
STDMETHODIMP AudioOutput::SetRate(double value) {
    if (owner_->Reentrant())
        return VFW_E_WRONG_STATE;
    ComPtr<IMediaSeeking> upstream;
    const auto hr = SeekingTarget(&upstream);
    return FAILED(hr) ? hr : upstream->SetRate(value);
}
FORWARD_SEEK(GetRate, (double* value), (value))
FORWARD_SEEK(GetPreroll, (LONGLONG * value), (value))
#undef FORWARD_SEEK
} // namespace zp
