#include "transport/SampleCopy.h"
#include <wrl/client.h>
#include <cstring>
using Microsoft::WRL::ComPtr;
namespace zp {
HRESULT CopySample(IMediaSample* source, IMediaSample* dest) noexcept {
    if (!source || !dest)
        return E_POINTER;
    const auto length = source->GetActualDataLength();
    if (length < 0 || length > source->GetSize() || length > dest->GetSize())
        return VFW_E_BUFFER_OVERFLOW;
    BYTE *src = nullptr, *dst = nullptr;
    auto hr = source->GetPointer(&src);
    if (FAILED(hr))
        return hr;
    hr = dest->GetPointer(&dst);
    if (FAILED(hr))
        return hr;
    if (length && (!src || !dst))
        return E_POINTER;
    if (length)
        std::memcpy(dst, src, static_cast<size_t>(length));
    ComPtr<IMediaSample2> src2, dst2;
    if (SUCCEEDED(source->QueryInterface(IID_PPV_ARGS(&src2))) &&
        SUCCEEDED(dest->QueryInterface(IID_PPV_ARGS(&dst2)))) {
        AM_SAMPLE2_PROPERTIES properties{};
        hr = src2->GetProperties(sizeof(properties), reinterpret_cast<BYTE*>(&properties));
        if (FAILED(hr))
            return hr;
        properties.pbBuffer = dst;
        properties.cbBuffer = dest->GetSize();
        hr = dst2->SetProperties(sizeof(properties), reinterpret_cast<BYTE*>(&properties));
        if (FAILED(hr))
            return hr;
    } else {
        REFERENCE_TIME start = 0, stop = 0;
        hr = source->GetTime(&start, &stop);
        hr = dest->SetTime(SUCCEEDED(hr) ? &start : nullptr, hr == S_OK ? &stop : nullptr);
        if (FAILED(hr))
            return hr;
        hr = dest->SetActualDataLength(length);
        if (FAILED(hr))
            return hr;
        hr = dest->SetSyncPoint(source->IsSyncPoint() == S_OK);
        if (FAILED(hr))
            return hr;
        hr = dest->SetDiscontinuity(source->IsDiscontinuity() == S_OK);
        if (FAILED(hr))
            return hr;
        hr = dest->SetPreroll(source->IsPreroll() == S_OK);
        if (FAILED(hr))
            return hr;
        AM_MEDIA_TYPE* type = nullptr;
        hr = source->GetMediaType(&type);
        if (FAILED(hr))
            return hr;
        hr = dest->SetMediaType(type);
        if (type) {
            if (type->cbFormat)
                CoTaskMemFree(type->pbFormat);
            if (type->pUnk)
                type->pUnk->Release();
            CoTaskMemFree(type);
        }
        if (FAILED(hr))
            return hr;
    }
    LONGLONG mediaStart = 0, mediaStop = 0;
    hr = source->GetMediaTime(&mediaStart, &mediaStop);
    return dest->SetMediaTime(SUCCEEDED(hr) ? &mediaStart : nullptr, SUCCEEDED(hr) ? &mediaStop : nullptr);
}
} // namespace zp
