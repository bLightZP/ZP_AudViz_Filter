#include "filter/Filter.h"
#include "effects/ProjectMPaths.h"
#include <optional>
#include "effects/Scripts.h"
#include "analysis/Presentation.h"
#include <dvdmedia.h>
#include "render/GpuScene.h"
#include "render/CpuScene.h"
#include "render/Timeline.h"
#include "render/OutputSize.h"
#include "render/AdaptiveResolution.h"
#include "transport/SampleCopy.h"
#include "transport/AllocatorBudget.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#ifdef ZP_TESTING
#include <dbghelp.h>
#include <cstdio>
#include <cstdlib>
#endif
using Microsoft::WRL::ComPtr;
namespace zp {
namespace {
thread_local Filter* streamingFilter = nullptr;
struct StreamingScope {
    Filter* previous;
    explicit StreamingScope(Filter* filter) noexcept : previous(streamingFilter) { streamingFilter = filter; }
    ~StreamingScope() { streamingFilter = previous; }
};
struct CallbackContext {
    Filter* filter;
    HMODULE module;
};
bool Paired(IPin* peer, IPin* expected) noexcept {
    if (!peer)
        return false;
    ComPtr<IPin> actual;
    return peer->ConnectedTo(&actual) == S_OK && actual.Get() == expected;
}
bool ValidAudio(const AM_MEDIA_TYPE* type) noexcept {
    return type && type->majortype == MEDIATYPE_Audio && (!type->cbFormat || type->pbFormat);
}
bool SameAudioType(const CMediaType& a, const CMediaType& b) noexcept {
    return a == b && a.bFixedSizeSamples == b.bFixedSizeSamples &&
           a.bTemporalCompression == b.bTemporalCompression && a.lSampleSize == b.lSampleSize &&
           a.pUnk == b.pUnk;
}
bool VideoLayout(const AM_MEDIA_TYPE& type, const ZPAudVizConfiguration& c, std::uint32_t& stride,
                 bool& bottomUp, std::uint32_t& bytes) noexcept {
    if (type.majortype != MEDIATYPE_Video || type.subtype != MEDIASUBTYPE_RGB32 || !type.pbFormat)
        return false;
    const BITMAPINFOHEADER* bitmap = nullptr;
    const RECT* source = nullptr;
    REFERENCE_TIME duration = 0;
    if (type.formattype == FORMAT_VideoInfo2 && type.cbFormat >= sizeof(VIDEOINFOHEADER2)) {
        const auto* info = reinterpret_cast<const VIDEOINFOHEADER2*>(type.pbFormat);
        bitmap = &info->bmiHeader;
        source = &info->rcSource;
        duration = info->AvgTimePerFrame;
    } else if (type.formattype == FORMAT_VideoInfo && type.cbFormat >= sizeof(VIDEOINFOHEADER)) {
        const auto* info = reinterpret_cast<const VIDEOINFOHEADER*>(type.pbFormat);
        bitmap = &info->bmiHeader;
        source = &info->rcSource;
        duration = info->AvgTimePerFrame;
    } else
        return false;
    if (bitmap->biWidth < static_cast<LONG>(c.width) || bitmap->biWidth > 16384 ||
        (bitmap->biHeight != static_cast<LONG>(c.height) &&
         bitmap->biHeight != -static_cast<LONG>(c.height)) ||
        bitmap->biPlanes != 1 || bitmap->biBitCount != 32 || bitmap->biCompression != BI_RGB ||
        bitmap->biSize != sizeof(BITMAPINFOHEADER))
        return false;
    // A wider surface is stride padding, not a request to change the logical picture.
    if ((!IsRectEmpty(source) || bitmap->biWidth != static_cast<LONG>(c.width)) &&
        (source->left || source->top || source->right != static_cast<LONG>(c.width) ||
         source->bottom != static_cast<LONG>(c.height)))
        return false;
    const auto expected = FrameTime(1, c.fpsNumerator, c.fpsDenominator);
    if (duration && (duration < expected - 1 || duration > expected + 1))
        return false;
    stride = static_cast<std::uint32_t>(bitmap->biWidth) * 4;
    bytes = stride * c.height;
    bottomUp = bitmap->biHeight > 0;
    return !bitmap->biSizeImage || bitmap->biSizeImage >= bytes;
}
ZPAudVizConfiguration CpuConfiguration(ZPAudVizConfiguration config) noexcept {
    const auto size = CpuOutputSize(config.width, config.height, config.viewportWidth, config.viewportHeight);
    config.width = size.width;
    config.height = size.height;
    return config;
}
HRESULT SetBuffers(IMemAllocator* allocator, ALLOCATOR_PROPERTIES desired, bool video = false) noexcept {
    if (!AllocatorFits(desired, video))
        return E_OUTOFMEMORY;
    ALLOCATOR_PROPERTIES actual{};
    auto request = desired;
    auto hr = allocator->SetProperties(&request, &actual);
    if (FAILED(hr))
        return hr;
    if (!AllocatorFits(actual, video))
        return E_OUTOFMEMORY;
    if (actual.cbBuffer < desired.cbBuffer || actual.cBuffers < desired.cBuffers ||
        actual.cbPrefix < desired.cbPrefix || actual.cbAlign < desired.cbAlign ||
        actual.cbAlign % desired.cbAlign)
        return VFW_E_BADALIGN;
    return S_OK;
}
} // namespace
AudioInput::AudioInput(Filter* f, CCritSec* lock, HRESULT* hr)
    : CBaseInputPin(NAME("audio input"), f, lock, hr, L"input"), owner_(f) {
    SetReconnectWhenActive(true);
}
AudioOutput::AudioOutput(Filter* f, CCritSec* lock, HRESULT* hr)
    : CBaseOutputPin(NAME("audio output"), f, lock, hr, L"audio"), owner_(f) {
    SetReconnectWhenActive(true);
}
VideoOutput::VideoOutput(Filter* f, CCritSec* lock, HRESULT* hr)
    : CBaseOutputPin(NAME("video output"), f, lock, hr, L"video"), owner_(f) {
    SetReconnectWhenActive(true);
}
HRESULT AudioInput::CheckMediaType(const CMediaType* type) {
    if (!ValidAudio(type))
        return VFW_E_TYPE_NOT_ACCEPTED;
    if (owner_->audio.IsConnected()) {
        if (owner_->state) {
            const auto accepted = owner_->audio.AcceptDynamic(type);
            return accepted == S_OK ? S_OK : VFW_E_TYPE_NOT_ACCEPTED;
        }
        CMediaType current;
        auto hr = owner_->audio.ConnectionMediaType(&current);
        if (FAILED(hr))
            return hr;
        if (!SameAudioType(current, *type))
            return VFW_E_TYPE_NOT_ACCEPTED;
    }
    return S_OK;
}
HRESULT AudioOutput::CheckMediaType(const CMediaType* type) {
    if (!ValidAudio(type))
        return VFW_E_TYPE_NOT_ACCEPTED;
    if (owner_->input.IsConnected()) {
        CMediaType current;
        auto hr = owner_->input.ConnectionMediaType(&current);
        if (FAILED(hr))
            return hr;
        if (!SameAudioType(current, *type))
            return VFW_E_TYPE_NOT_ACCEPTED;
    }
    return S_OK;
}
HRESULT AudioOutput::GetMediaType(int index, CMediaType* type) {
    if (!type)
        return E_POINTER;
    if (index < 0)
        return E_INVALIDARG;
    if (index > 0)
        return VFW_S_NO_MORE_ITEMS;
    if (!owner_->input.IsConnected())
        return VFW_S_NO_MORE_ITEMS;
    return owner_->input.ConnectionMediaType(type);
}
STDMETHODIMP AudioInput::GetAllocator(IMemAllocator** allocator) {
    std::lock_guard<std::recursive_mutex> control(owner_->controlMutex);
    if (!allocator)
        return E_POINTER;
    CAutoLock guard(m_pLock);
    if (auto* downstream = owner_->audio.Allocator()) {
        *allocator = downstream;
        downstream->AddRef();
        offeredAllocator_ = downstream;
        return S_OK;
    }
    const auto hr = CBaseInputPin::GetAllocator(allocator);
    if (SUCCEEDED(hr))
        offeredAllocator_ = *allocator;
    return hr;
}
HRESULT AudioInput::BreakConnect() {
    offeredAllocator_.Reset();
    return CBaseInputPin::BreakConnect();
}
STDMETHODIMP AudioInput::NotifyAllocator(IMemAllocator* allocator, BOOL readOnly) {
    std::lock_guard<std::recursive_mutex> control(owner_->controlMutex);
    if (!allocator)
        return E_POINTER;
    ALLOCATOR_PROPERTIES incoming{};
    auto hr = allocator->GetProperties(&incoming);
    if (FAILED(hr))
        return hr;
    if (incoming.cbBuffer <= 0 || incoming.cbAlign <= 0)
        return E_INVALIDARG;
    if (!AllocatorFits(incoming))
        return E_OUTOFMEMORY;
    if (auto* downstream = owner_->audio.Allocator()) {
        if (downstream != allocator) {
            ALLOCATOR_PROPERTIES desired{};
            hr = downstream->GetProperties(&desired);
            if (FAILED(hr))
                return hr;
            if (desired.cbBuffer < incoming.cbBuffer) {
                desired.cbBuffer = incoming.cbBuffer;
                hr = SetBuffers(downstream, desired);
                if (FAILED(hr))
                    return hr;
                hr = owner_->audio.NotifyOutputAllocator(downstream, FALSE);
                if (FAILED(hr))
                    return hr;
            }
        } else {
            hr = owner_->audio.NotifyOutputAllocator(downstream, readOnly);
            if (FAILED(hr))
                return hr;
        }
    }
    hr = CBaseInputPin::NotifyAllocator(allocator, readOnly);
    if (SUCCEEDED(hr))
        owner_->RefreshAudioRoute();
    return hr;
}
STDMETHODIMP AudioInput::GetAllocatorRequirements(ALLOCATOR_PROPERTIES* properties) {
    std::lock_guard<std::recursive_mutex> control(owner_->controlMutex);
    if (!properties)
        return E_POINTER;
    ZeroMemory(properties, sizeof(*properties));
    return owner_->audio.Requirements(properties);
}
HRESULT AudioOutput::Requirements(ALLOCATOR_PROPERTIES* properties) noexcept {
    return m_pInputPin ? m_pInputPin->GetAllocatorRequirements(properties) : E_NOTIMPL;
}
HRESULT AudioOutput::NotifyOutputAllocator(IMemAllocator* allocator, BOOL readOnly) noexcept {
    if (!m_pInputPin)
        return VFW_E_NOT_CONNECTED;
    ALLOCATOR_PROPERTIES required{}, actual{};
    m_pInputPin->GetAllocatorRequirements(&required);
    auto hr = allocator->GetProperties(&actual);
    if (FAILED(hr))
        return hr;
    if (actual.cbBuffer < required.cbBuffer || actual.cBuffers < required.cBuffers ||
        actual.cbPrefix < required.cbPrefix ||
        (required.cbAlign > 1 && (actual.cbAlign < required.cbAlign || actual.cbAlign % required.cbAlign)))
        return VFW_E_BADALIGN;
    return m_pInputPin->NotifyAllocator(allocator, readOnly);
}
HRESULT AudioOutput::DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* props) {
    props->cBuffers = std::max(props->cBuffers, 4L);
    props->cbBuffer = std::max(props->cbBuffer, 65536L);
    props->cbAlign = std::max(props->cbAlign, 1L);
    props->cbPrefix = std::max(props->cbPrefix, 0L);
    if (auto* upstream = owner_->input.Allocator()) {
        ALLOCATOR_PROPERTIES incoming{};
        auto hr = upstream->GetProperties(&incoming);
        if (FAILED(hr))
            return hr;
        props->cbBuffer = std::max(props->cbBuffer, incoming.cbBuffer);
    }
    return SetBuffers(allocator, *props);
}
HRESULT AudioOutput::DecideAllocator(IMemInputPin* pin, IMemAllocator** allocator) {
    // Share only an allocator offered by this filter. An upstream-owned pool may
    // still require setup in its owner's Active(), before that owner commits it.
    // Committing that pool here would break such sources (e.g. AC3Filter).
    if (auto* upstream = owner_->input.Allocator(); owner_->input.CanShareAllocator(upstream)) {
        ALLOCATOR_PROPERTIES required{}, actual{};
        pin->GetAllocatorRequirements(&required);
        auto hr = upstream->GetProperties(&actual);
        if (SUCCEEDED(hr) && AllocatorFits(actual) && actual.cbBuffer >= required.cbBuffer &&
            actual.cBuffers >= required.cBuffers && actual.cbPrefix >= required.cbPrefix &&
            (required.cbAlign <= 1 || (actual.cbAlign % required.cbAlign) == 0)) {
            hr = pin->NotifyAllocator(upstream, TRUE);
            if (SUCCEEDED(hr)) {
                *allocator = upstream;
                upstream->AddRef();
                return S_OK;
            }
        }
    }
    return CBaseOutputPin::DecideAllocator(pin, allocator);
}
STDMETHODIMP AudioOutput::Notify(IBaseFilter*, Quality quality) {
    return owner_->input.ForwardQuality(quality);
}
HRESULT AudioInput::ForwardQuality(Quality& quality) {
    ComPtr<IQualityControl> sink;
    ComPtr<IPin> upstream;
    {
        CAutoLock guard(m_pLock);
        sink = m_pQSink;
        upstream = m_Connected;
    }
    if (!sink && upstream)
        upstream.As(&sink);
    return sink ? sink->Notify(owner_, quality) : VFW_E_NOT_FOUND;
}
STDMETHODIMP AudioInput::Receive(IMediaSample* sample) {
    return owner_->ReceiveAudio(sample);
}
STDMETHODIMP AudioInput::BeginFlush() {
    CBaseInputPin::BeginFlush();
    return owner_->BeginBoundary();
}
STDMETHODIMP AudioInput::EndFlush() {
    auto hr = owner_->EndBoundary();
    CBaseInputPin::EndFlush();
    return hr;
}
STDMETHODIMP AudioInput::NewSegment(REFERENCE_TIME a, REFERENCE_TIME b, double r) {
    return owner_->Segment(a, b, r);
}
STDMETHODIMP AudioInput::EndOfStream() {
    return owner_->Eos();
}

STDMETHODIMP AudioInput::ReceiveConnection(IPin* pin, const AM_MEDIA_TYPE* type) {
    if (owner_->Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> guard(owner_->controlMutex);
    // QueryAccept during streaming also serves sample-attached changes. A new
    // physical connection, however, has no attached sample to notify the other
    // branch. Require the existing output type or a coordinated output reconnect.
    if (type && owner_->audio.IsConnected()) {
        CMediaType current;
        auto hr = owner_->audio.ConnectionMediaType(&current);
        if (FAILED(hr))
            return hr;
        HRESULT prepared = S_OK;
        CMediaType proposed(*type, &prepared);
        if (FAILED(prepared))
            return prepared;
        if (!SameAudioType(current, proposed))
            return VFW_E_TYPE_NOT_ACCEPTED;
    }
    return CBaseInputPin::ReceiveConnection(pin, type);
}
STDMETHODIMP AudioOutput::Connect(IPin* pin, const AM_MEDIA_TYPE* type) {
    if (owner_->Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> guard(owner_->controlMutex);
    return CBaseOutputPin::Connect(pin, type);
}
STDMETHODIMP VideoOutput::Connect(IPin* pin, const AM_MEDIA_TYPE* type) {
    return owner_->ConnectVideo(pin, type);
}
STDMETHODIMP AudioInput::Disconnect() {
    return owner_->DisconnectPin(0);
}
STDMETHODIMP AudioOutput::Disconnect() {
    return owner_->DisconnectPin(1);
}
STDMETHODIMP VideoOutput::Disconnect() {
    return owner_->DisconnectPin(2);
}
HRESULT AudioInput::CompleteConnect(IPin* pin) {
    auto hr = CBaseInputPin::CompleteConnect(pin);
    if (SUCCEEDED(hr))
        owner_->RefreshAudioRoute();
    return hr;
}
HRESULT AudioOutput::CompleteConnect(IPin* pin) {
    auto hr = CBaseOutputPin::CompleteConnect(pin);
    if (SUCCEEDED(hr))
        owner_->RefreshAudioRoute();
    return hr;
}

static HRESULT MakeVideoType(int index, CMediaType* type, const ZPAudVizConfiguration& c,
                             unsigned aspectWidth, unsigned aspectHeight) {
    if (!type)
        return E_POINTER;
    if (index < 0)
        return E_INVALIDARG;
    if (index > 3)
        return VFW_S_NO_MORE_ITEMS;
    type->InitMediaType();
    type->SetType(&MEDIATYPE_Video);
    type->SetSubtype(&MEDIASUBTYPE_RGB32);
    type->SetTemporalCompression(FALSE);
    type->SetSampleSize(c.width * c.height * 4);
    BITMAPINFOHEADER* bitmap = nullptr;
    const auto duration = FrameTime(1, c.fpsNumerator, c.fpsDenominator);
    if (index < 2) {
        type->SetFormatType(&FORMAT_VideoInfo2);
        auto* info = reinterpret_cast<VIDEOINFOHEADER2*>(type->AllocFormatBuffer(sizeof(VIDEOINFOHEADER2)));
        if (!info)
            return E_OUTOFMEMORY;
        ZeroMemory(info, sizeof(*info));
        info->AvgTimePerFrame = duration;
        info->dwPictAspectRatioX = aspectWidth;
        info->dwPictAspectRatioY = aspectHeight;
        SetRect(&info->rcSource, 0, 0, c.width, c.height);
        info->rcTarget = info->rcSource;
        info->dwInterlaceFlags = 0;
        bitmap = &info->bmiHeader;
    } else {
        type->SetFormatType(&FORMAT_VideoInfo);
        auto* info = reinterpret_cast<VIDEOINFOHEADER*>(type->AllocFormatBuffer(sizeof(VIDEOINFOHEADER)));
        if (!info)
            return E_OUTOFMEMORY;
        ZeroMemory(info, sizeof(*info));
        info->AvgTimePerFrame = duration;
        SetRect(&info->rcSource, 0, 0, c.width, c.height);
        info->rcTarget = info->rcSource;
        bitmap = &info->bmiHeader;
    }
    bitmap->biSize = sizeof(*bitmap);
    bitmap->biWidth = c.width;
    bitmap->biHeight = (index % 2) ? -static_cast<LONG>(c.height) : static_cast<LONG>(c.height);
    bitmap->biPlanes = 1;
    bitmap->biBitCount = 32;
    bitmap->biCompression = BI_RGB;
    bitmap->biSizeImage = c.width * c.height * 4;
    return S_OK;
}
HRESULT VideoOutput::GetMediaType(int index, CMediaType* type) {
    const auto full = owner_->ConfigurationSnapshot();
    const auto output = owner_->PreferCpuSize() ? CpuConfiguration(full) : full;
    return MakeVideoType(index, type, output, full.width, full.height);
}
HRESULT VideoOutput::CheckMediaType(const CMediaType* type) {
    if (!type)
        return E_POINTER;
    std::uint32_t stride = 0, bytes = 0;
    bool bottomUp = false;
    const auto full = owner_->ConfigurationSnapshot();
    {
        CAutoLock guard(m_pLock);
        if (sizeProposal_.size && VideoLayout(*type, sizeProposal_, stride, bottomUp, bytes)) return S_OK;
    }
    return VideoLayout(*type, owner_->PreferCpuSize() ? CpuConfiguration(full) : full, stride, bottomUp, bytes)
               ? S_OK
               : VFW_E_TYPE_NOT_ACCEPTED;
}
void VideoOutput::SetSizeProposal(const ZPAudVizConfiguration* proposal) noexcept {
    CAutoLock guard(m_pLock);
    sizeProposal_ = proposal ? *proposal : ZPAudVizConfiguration{};
}
HRESULT VideoOutput::DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* props) {
    std::uint32_t stride = 0, bytes = 0;
    bool bottomUp = false;
    const auto full = owner_->ConfigurationSnapshot();
    if (!VideoLayout(m_mt, owner_->PreferCpuSize() ? CpuConfiguration(full) : full, stride, bottomUp, bytes))
        return VFW_E_TYPE_NOT_ACCEPTED;
    props->cbBuffer = std::max(props->cbBuffer, static_cast<LONG>(bytes));
    props->cBuffers = std::max(props->cBuffers, 4L);
    props->cbAlign = std::max(props->cbAlign, 1L);
    props->cbPrefix = std::max(props->cbPrefix, 0L);
    if (owner_->TracksViewport()) {
        // A committed allocator cannot grow during playback. Reserve growth space once,
        // with a smaller retry for renderers imposing tighter allocation requirements.
        auto room = *props;
        const LONG maximum = owner_->PreferCpuSize() ? 640 * 360 * 4 : 3840 * 2160 * 4;
        room.cbBuffer = std::max(room.cbBuffer, maximum);
        auto hr = SetBuffers(allocator, room, true);
        // Some renderer allocators substitute their initial surface size on the
        // first SetProperties call. They can honor the reservation before Commit.
        if (hr == VFW_E_BADALIGN) hr = SetBuffers(allocator, room, true);
        if (SUCCEEDED(hr)) return S_OK;
    }
    return SetBuffers(allocator, *props, true);
}
HRESULT VideoOutput::CompleteConnect(IPin* pin) {
    const auto hr = CBaseOutputPin::CompleteConnect(pin);
    owner_->VideoResult(hr);
    if (SUCCEEDED(hr))
        owner_->VideoConnected();
    return hr;
}
HRESULT VideoOutput::RememberMediaType(const CMediaType& type, const ZPAudVizConfiguration* acceptedSize) noexcept {
    // Allocator-attached formats are the current connection layout, including
    // RGB row direction and padding. They must survive render-worker restarts.
    CAutoLock guard(m_pLock);
    // An older queued frame must not undo a newer renderer-provided pitch or orientation.
    unsigned stride, bytes;
    bool bottomUp;
    if (acceptedSize && VideoLayout(m_mt, *acceptedSize, stride, bottomUp, bytes))
        return S_OK;
    if (m_mt == type)
        return S_OK;
    const auto hr = SetMediaType(&type);
    if (SUCCEEDED(hr))
        IncrementTypeVersion();
    return hr;
}
Filter::Filter(HRESULT* hr) : Filter(hr, prefs::LoadStartup()) {}
Filter::Filter(HRESULT* hr, const prefs::Startup& saved)
    : CBaseFilter(NAME("ZP AudViz transport prototype"), nullptr, &lock_, CLSID_ZPAudViz),
      input(this, &lock_, hr), audio(this, &lock_, hr), video(this, &videoLock_, hr), appliedSettingsRevision_(saved.header.revision), effects_(saved.tuning) {
#ifdef ZP_TESTING
    // Diagnostics belong only to the private test DLL's static CRT. Production
    // never replaces the host's terminate/error handlers.
    std::set_terminate([] {
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        void* stack[32]{};
        auto count = CaptureStackBackTrace(0, 32, stack, nullptr);
        for (USHORT i = 0; i < count; ++i) {
            alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO) + 512]{};
            auto* symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 511;
            DWORD64 displacement = 0;
            if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stack[i]), &displacement, symbol))
                std::fprintf(stderr, "terminate: %s + %llu\n", symbol->Name, displacement);
        }
        std::fflush(stderr);
        _exit(86);
    });
#endif
    auto defaults = ZPAudVizDefaultConfiguration();
    autoResolution_ = !saved.header.disableAutoResolution;
    defaults.fpsNumerator = saved.header.num;
    defaults.fpsDenominator = saved.header.den;
    defaults.resolutionLimit = saved.header.limit;
    if ((saved.header.rateRevision || saved.header.limitRevision) && SUCCEEDED(SetConfiguration(&defaults)))
        startupOutput_ = StartupOutput::Saved;
    effects::ScriptFilterOpened();
    *hr = S_OK;
}
Filter::~Filter() {
    StopWorkers();
    effects::ScriptFilterClosed();
}
CBasePin* Filter::GetPin(int index) {
    switch (index) {
    case 0:
        return &input;
    case 1:
        return &audio;
    case 2:
        return &video;
    default:
        return nullptr;
    }
}
STDMETHODIMP Filter::NonDelegatingQueryInterface(REFIID iid, void** result) {
    if (!result)
        return E_POINTER;
    if (iid == IID_IZPAudVizSettings)
        return GetInterface(static_cast<IZPAudVizSettings*>(this), result);
    if (iid == IID_IZPAudVizViewport)
        return GetInterface(static_cast<IZPAudVizViewport*>(this), result);
    if (iid == IID_IZPAudVizControl)
        return GetInterface(static_cast<IZPAudVizControl*>(this), result);
    if (iid == IID_ISpecifyPropertyPages || iid == __uuidof(ISpecifyPropertyPages2))
        return GetInterface(static_cast<ISpecifyPropertyPages2*>(this), result);
    if (iid == __uuidof(IPageEffectLibrary))
        return GetInterface(static_cast<IPageEffectLibrary*>(this), result);
    if (iid == __uuidof(IPageSettings))
        return GetInterface(static_cast<IPageSettings*>(this), result);
    if (iid == IID_IZPAudVizEffects)
        return GetInterface(static_cast<IZPAudVizEffects*>(this), result);
#ifdef ZP_TESTING
    if (iid == IID_IZPAudVizTestControl)
        return GetInterface(static_cast<IZPAudVizTestControl*>(this), result);
#endif
    return CBaseFilter::NonDelegatingQueryInterface(iid, result);
}
STDMETHODIMP Filter::GetCapabilities(ZPAudVizCapabilities* value) {
    if (!value)
        return E_POINTER;
    if (value->size != sizeof(*value) || value->version != ZP_ABI_VERSION)
        return E_INVALIDARG;
    *value = {sizeof(*value),
              ZP_ABI_VERSION,
              ZP_CAP_RESOLUTION_LIMIT | ZP_CAP_AUDIO_ANALYSIS | ZP_CAP_CPU_FALLBACK,
              16384,
              16384,
              ZP_RESOLUTION_1440P,
              ZP_RESOLUTION_4K,
              0};
    return S_OK;
}
static HRESULT ValidateConfiguration(const ZPAudVizConfiguration* value) noexcept {
    if (value->size != sizeof(*value) || value->version != ZP_ABI_VERSION || value->renderPolicy ||
        (value->resolutionLimit && !prefs::ValidLimit(value->resolutionLimit)) ||
        !value->width || !value->height || value->width > 16384 || value->height > 16384 ||
        !value->viewportWidth || !value->viewportHeight || !prefs::ValidRate(value->fpsNumerator, value->fpsDenominator))
        return E_INVALIDARG;
    for (auto reserved : value->reserved)
        if (reserved)
            return E_INVALIDARG;
    return S_OK;
}
STDMETHODIMP Filter::SetConfiguration(const ZPAudVizConfiguration* value) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    if (!value)
        return E_POINTER;
    const auto valid = ValidateConfiguration(value);
    if (FAILED(valid))
        return valid;
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    auto candidate = *value;
    if (startupOutput_.exchange(StartupOutput::Complete) == StartupOutput::Saved) {
        // The player supplies display defaults when it attaches each new graph.
        candidate.fpsNumerator = requestedConfiguration_.fpsNumerator;
        candidate.fpsDenominator = requestedConfiguration_.fpsDenominator;
        candidate.resolutionLimit = requestedConfiguration_.resolutionLimit;
    }
    return ConfigureOutput(candidate);
}
void Filter::ApplyViewport(ZPAudVizConfiguration& c) const noexcept {
    c.viewportWidth = viewportWidth_;
    c.viewportHeight = viewportHeight_;
    c.resolutionLimit = viewportLimit_;
    const auto size = FitOutput(viewportWidth_, viewportHeight_, viewportLimit_);
    c.width = size.width;
    c.height = size.height;
}
// Called under lock_ only after the current wire format is known to work.
void Filter::AcceptSize(const ZPAudVizConfiguration& config) noexcept {
    configuration = config;
    connectedViewport_ = viewportMode_;
    resolutionCapped_ = connectedViewport_
        ? config.width != config.viewportWidth || config.height != config.viewportHeight
        : fixedCapped_ || config.width != fixedConfiguration_.width || config.height != fixedConfiguration_.height;
}
STDMETHODIMP Filter::SetViewportSize(uint32_t width, uint32_t height) {
    if (Reentrant()) return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    CAutoLock guard(&lock_);
    if (!width || !height) {
        viewportDue_ = UINT64_MAX; // Keep the last visible frame size while minimized.
        return S_OK;
    }
    if (viewportMode_ && width == viewportWidth_ && height == viewportHeight_ && viewportDue_ != UINT64_MAX)
        return S_OK;
    viewportWidth_ = width;
    viewportHeight_ = height;
    viewportMode_ = true;
    viewportDue_ = GetTickCount64() + 250;
    ++viewportRevision_;
    if (!video.IsConnected()) {
        ApplyViewport(configuration);
        resolutionCapped_ = configuration.width != width || configuration.height != height;
    }
    queueChanged_.notify_all();
    return S_OK;
}
HRESULT Filter::ConfigureOutput(ZPAudVizConfiguration candidate) {
    CAutoLock guard(&lock_);
    if (!candidate.resolutionLimit)
        candidate.resolutionLimit = ZP_RESOLUTION_1440P;
    requestedConfiguration_ = candidate; // Preserve physical dimensions even when capped.
    const bool limitChanged = viewportLimit_ != candidate.resolutionLimit;
    viewportLimit_ = candidate.resolutionLimit;
    if (viewportMode_) {
        candidate.width = candidate.viewportWidth = viewportWidth_;
        candidate.height = candidate.viewportHeight = viewportHeight_;
    }
    const auto effective = FitOutput(candidate.width, candidate.height, candidate.resolutionLimit);
    const bool capped = effective.width != candidate.width || effective.height != candidate.height;
    candidate.width = effective.width;
    candidate.height = effective.height;
    if (video.IsConnected()) {
        if (viewportMode_ && candidate.seed == configuration.seed &&
            candidate.fpsNumerator == configuration.fpsNumerator && candidate.fpsDenominator == configuration.fpsDenominator) {
            pendingConfigurationValid_ = false;
            reconnectRequired_ = suspended_.load();
            if (viewportDue_ != UINT64_MAX) viewportDue_ = GetTickCount64() + 250;
            ++viewportRevision_;
            queueChanged_.notify_all();
            return S_OK;
        }
        // Retain the current valid connection until the host reconnects video.
        if (limitChanged && viewportMode_) {
            if (viewportDue_ != UINT64_MAX) viewportDue_ = GetTickCount64() + 250;
            ++viewportRevision_;
            queueChanged_.notify_all();
        }
        pendingConfiguration_ = candidate;
        pendingCapped_ = capped;
        pendingConfigurationValid_ = true;
        reconnectRequired_ = true;
        return ZP_S_RECONNECT_REQUIRED;
    }
    configuration = fixedConfiguration_ = candidate;
    resolutionCapped_ = fixedCapped_ = capped;
    pendingConfigurationValid_ = false;
    reconnectRequired_ = false;
    return S_OK;
}
ZPAudVizConfiguration Filter::ConfigurationSnapshot() noexcept {
    CAutoLock guard(&lock_);
    return configuration;
}
STDMETHODIMP Filter::GetStatus(ZPAudVizStatus* value) {
    if (!value)
        return E_POINTER;
    if (value->size != sizeof(*value) || value->version != ZP_ABI_VERSION)
        return E_INVALIDARG;
    CAutoLock guard(&lock_);
    std::shared_ptr<analysis::Analyzer> analyzer;
    {
        std::lock_guard<std::mutex> audioGuard(audioMutex_);
        analyzer = analyzer_;
    }
    const auto wire = connectedCpuSize_ ? CpuConfiguration(configuration) : configuration;
    *value = {sizeof(*value),
              ZP_ABI_VERSION,
              state.load(),
              renderMode_.load(),
              videoResult_.load(),
              ZP_STATUS_PROTOTYPE | (localClock_ ? ZP_STATUS_LOCAL_CLOCK : 0) |
                  (resolutionCapped_ ? ZP_STATUS_RESOLUTION_CAPPED : 0) |
                  (reconnectRequired_ ? ZP_STATUS_RECONNECT_REQUIRED : 0) |
                  (suspended_ ? ZP_STATUS_VIDEO_SUSPENDED : 0) | (degraded_ ? ZP_STATUS_DEGRADED : 0) |
                  (FAILED(audioResult_.load()) ? ZP_STATUS_AUDIO_FAULT : 0) |
                  (timingEstimated_ ? ZP_STATUS_ESTIMATED_TIMING : 0),
              wire.width,
              wire.height,
              configuration.fpsNumerator,
              configuration.fpsDenominator *
                  (renderMode_ == 2 && !autoResolution_
                       ? static_cast<std::uint32_t>(std::max<std::uint64_t>(
                             1, (configuration.fpsNumerator + 15ull * configuration.fpsDenominator - 1) /
                                    (15ull * configuration.fpsDenominator)))
                       : 1),
              generated_.load(),
              delivered_.load(),
              dropped_.load(),
              audioSamples_.load(),
              audioBytes_.load(),
              readbackBusy_.load(),
              readbackNs_.load(),
              copyNs_.load(),
              maxQueue_.load(),
              configuration.resolutionLimit,
              audioResult_.load(),
              analysisMode_.load(),
              analyzer ? static_cast<std::uint32_t>(std::min<std::uint64_t>(UINT32_MAX, analyzer->Dropped()))
                       : 0};
    return S_OK;
}
// All pin mutations and worker start/stop operations use controlMutex. Streaming
// only takes the short audio/queue locks and never waits on video lifecycle work.
std::shared_ptr<Filter::AudioRoute> Filter::AudioSnapshot() noexcept {
    std::lock_guard<std::mutex> guard(audioMutex_);
    return audioRoute_;
}
void Filter::RefreshAudioRoute() noexcept {
    try {
        std::lock_guard<std::recursive_mutex> control(controlMutex);
        if (!input.IsConnected() || !audio.IsConnected() || !input.Allocator() || !audio.Allocator())
            return;
        auto route = std::make_shared<AudioRoute>();
        route->incoming = input.Allocator();
        route->outgoing = audio.Allocator();
        route->receiver = audio.Receiver();
        audio.ConnectedTo(&route->peer);
        CMediaType type;
        input.ConnectionMediaType(&type);
        const auto format = analysis::ParseAudioFormat(type);
        if (state) {
            ALLOCATOR_PROPERTIES actual{};
            auto hr = route->outgoing->GetProperties(&actual);
            if (SUCCEEDED(hr))
                hr = AllocatorFits(actual) ? route->outgoing->Commit() : E_OUTOFMEMORY;
            if (FAILED(hr)) {
                audioResult_ = hr;
                return;
            }
        }
        std::lock_guard<std::mutex> guard(audioMutex_);
        audioRoute_ = std::move(route);
        analysisFormat_ = format;
        audioResult_ = S_OK;
    } catch (...) {
        audioResult_ = E_OUTOFMEMORY;
    }
}
void Filter::DrainAudio() noexcept {
    StreamingScope streaming(this);
    std::shared_ptr<AudioRoute> old;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        old = std::move(audioRoute_);
    }
    if (old) {
        if (Paired(old->peer.Get(), &audio))
            old->peer->BeginFlush();
        old->outgoing->Decommit(); // Release a Receive waiting for a copy buffer.
    }
    std::unique_lock<std::mutex> guard(audioMutex_);
    audioIdle_.wait(guard, [this] { return activeAudio_ == 0; });
    guard.unlock();
    if (old && Paired(old->peer.Get(), &audio))
        old->peer->EndFlush();
}
void Filter::ApplyPending() noexcept {
    CAutoLock guard(&lock_);
    if (pendingConfigurationValid_) {
        configuration = fixedConfiguration_ = pendingConfiguration_;
        fixedCapped_ = pendingCapped_;
        pendingConfigurationValid_ = false;
    }
    if (viewportMode_) {
        ApplyViewport(configuration);
        resolutionCapped_ = configuration.width != viewportWidth_ || configuration.height != viewportHeight_;
    } else {
        configuration = fixedConfiguration_;
        resolutionCapped_ = fixedCapped_;
    }
    reconnectRequired_ = false;
}
bool Filter::Reentrant() const noexcept {
    return streamingFilter == this;
}
void Filter::RequestControl(unsigned requests) noexcept {
    controlRequests_.fetch_or(requests);
    if (controlScheduled_.exchange(true))
        return;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&ControlCallback), &module)) {
        controlScheduled_ = false;
        videoResult_ = HRESULT_FROM_WIN32(GetLastError());
        return;
    }
    auto* context = new (std::nothrow) CallbackContext{this, module};
    if (!context) {
        FreeLibrary(module);
        controlScheduled_ = false;
        videoResult_ = E_OUTOFMEMORY;
        return;
    }
    NonDelegatingAddRef();
    if (!TrySubmitThreadpoolCallback(&ControlCallback, context, nullptr)) {
        videoResult_ = HRESULT_FROM_WIN32(GetLastError());
        delete context;
        controlScheduled_ = false;
        NonDelegatingRelease();
        FreeLibrary(module);
    }
}
void CALLBACK Filter::ControlCallback(PTP_CALLBACK_INSTANCE instance, void* value) noexcept {
    auto* context = static_cast<CallbackContext*>(value);
    auto* filter = context->filter;
    auto module = context->module;
    delete context;
    FreeLibraryWhenCallbackReturns(instance, module);
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    do {
        const auto work = filter->controlRequests_.exchange(0);
        {
            std::lock_guard<std::recursive_mutex> control(filter->controlMutex);
            if (work & 2)
                filter->Stop();
            for (unsigned i = 0; i < 3; ++i)
                if (work & (4u << i))
                    filter->DisconnectPin(i);
            if (work & 1) {
                filter->StopWorkers();
                if (filter->state && !filter->flushing_)
                    filter->StartWorkers();
            }
        }
        filter->controlScheduled_ = false;
    } while (filter->controlRequests_ && !filter->controlScheduled_.exchange(true));
    if (SUCCEEDED(com))
        CoUninitialize();
    filter->NonDelegatingRelease();
}
HRESULT Filter::DisconnectPin(unsigned pin) noexcept {
    if (Reentrant()) {
        RequestControl(4u << pin);
        return ZP_S_OPERATION_PENDING;
    }
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    if (pin == 2) {
        StopWorkers();
        auto hr = video.Detach();
        preparedGpu_.reset();
        preparedGpuResult_ = S_FALSE;
        // Preserve a declined CPU format across the requested video-only reconnect.
        if (!suspended_ || !reconnectRequired_) preferCpuSize_ = false;
        connectedCpuSize_ = false;
        ApplyPending();
        return hr;
    }
    DrainAudio();
    auto hr = pin == 0 ? input.Detach() : audio.Detach();
    return hr;
}
HRESULT Filter::ConnectVideo(IPin* peer, const AM_MEDIA_TYPE* type) {
    if (Reentrant()) return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> guard(controlMutex);
    if (!peer) return E_POINTER;
    if (video.IsConnected()) return VFW_E_ALREADY_CONNECTED;
    const auto config = ConfigurationSnapshot();
    const auto native = CpuConfiguration(config);
    if (!preferCpuSize_ && (config.width != native.width || config.height != native.height)) {
        preparedGpu_.reset(new (std::nothrow) GpuScene);
        preparedGpuResult_ = preparedGpu_ ? preparedGpu_->Initialize(config.width, config.height, config.seed) : E_OUTOFMEMORY;
#ifdef ZP_TESTING
        if (faults_.fetch_and(~1u) & 1u) preparedGpuResult_ = DXGI_ERROR_UNSUPPORTED;
#endif
        if (FAILED(preparedGpuResult_)) {
            preparedGpu_.reset();
            preferCpuSize_ = true;
        }
    }
    const auto hr = video.CBaseOutputPin::Connect(peer, type);
    if (FAILED(hr)) {
        preparedGpu_.reset();
        preparedGpuResult_ = S_FALSE;
    }
    return hr;
}
void Filter::VideoConnected() noexcept {
    connectedViewport_ = viewportMode_;
    connectedCpuSize_ = preferCpuSize_.load();
    startupOutput_ = StartupOutput::Complete;
    if (state && !flushing_)
        RequestControl(1);
}
HRESULT Filter::StartWorkers() noexcept {
    if (renderThread_.joinable() || deliveryThread_.joinable() || analysisThread_.joinable() ||
        !video.IsConnected() || !state || flushing_)
        return S_OK;
    try {
        auto session = std::make_shared<VideoSession>();
        session->allocator = video.Allocator();
        session->receiver = video.Receiver();
        video.ConnectedTo(&session->peer);
        PIN_INFO info{};
        if (SUCCEEDED(session->peer->QueryPinInfo(&info)))
            session->peerFilter.Attach(info.pFilter);
        session->config = ConfigurationSnapshot();
        CMediaType type;
        auto hr = video.ConnectionMediaType(&type);
        if (FAILED(hr) || (!VideoLayout(type, session->config, session->stride, session->bottomUp, session->bytes) &&
                           !VideoLayout(type, CpuConfiguration(session->config), session->stride, session->bottomUp, session->bytes))) {
            videoResult_ = VFW_E_TYPE_NOT_ACCEPTED;
            return S_OK;
        }
        session->mediaType = std::make_shared<CMediaType>(type, &hr);
        if (FAILED(hr)) {
            videoResult_ = hr;
            return S_OK;
        }
        ALLOCATOR_PROPERTIES actual{};
        hr = session->allocator->GetProperties(&actual);
        if (SUCCEEDED(hr))
            hr = AllocatorFits(actual, true) ? session->allocator->Commit() : E_OUTOFMEMORY;
#ifdef ZP_TESTING
        if (faults_.fetch_and(~4u) & 4u)
            hr = E_OUTOFMEMORY;
#endif
        suspended_ = FAILED(hr);
        reconnectRequired_ = pendingConfigurationValid_;
        videoResult_ = hr;
        stopping_ = false;
        renderDone_ = suspended_.load();
        renderAlive_ = !suspended_.load();
        videoEosSent_ = false;
        ++generation_;
        session->preparedGpu = std::move(preparedGpu_);
        session->preparedGpuResult = preparedGpuResult_;
        if (session->preparedGpuResult == S_FALSE &&
            actual.cbBuffer < static_cast<LONG>(session->config.width * session->config.height * 4))
            session->preparedGpuResult = VFW_E_BUFFER_OVERFLOW;
        preparedGpuResult_ = S_FALSE;
        session_ = session;
        if (!suspended_) {
            session->analyzer = std::make_shared<analysis::Analyzer>();
            {
                std::lock_guard<std::mutex> guard(audioMutex_);
                analyzer_ = session->analyzer;
            }
            analysisThread_ = std::thread([this, engine = session->analyzer] {
                streamingFilter = this;
                while (!stopping_) {
                    if (!engine->ProcessOne())
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                streamingFilter = nullptr;
            });
        }
        deliveryThread_ = std::thread([this, session] { DeliveryLoop(session); });
        if (!suspended_)
            renderThread_ = std::thread([this, session] { RenderLoop(session); });
        return S_OK;
    } catch (...) {
        StopWorkers();
        videoResult_ = E_OUTOFMEMORY;
        suspended_ = true;
        return S_OK;
    }
}
void Filter::StopWorkers() noexcept {
    StreamingScope streaming(this);
    stopping_ = true;
    ++generation_;
    queueChanged_.notify_all();
    const auto old = session_;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        if (analyzer_)
            analyzer_->Stop();
        analyzer_.reset();
    }
    if (old) {
        if (Paired(old->peer.Get(), &video))
            old->peer->BeginFlush();
        old->allocator->Decommit();
    }
    if (renderThread_.joinable())
        renderThread_.join();
    if (analysisThread_.joinable())
        analysisThread_.join();
    {
        std::lock_guard<std::mutex> guard(queueMutex_);
        queue_.clear();
    }
    queueChanged_.notify_all();
    if (deliveryThread_.joinable())
        deliveryThread_.join();
    if (old && Paired(old->peer.Get(), &video))
        old->peer->EndFlush();
    session_.reset();
    renderMode_ = 0;
    analysisMode_ = 0;
    effects_.Inactive();
}
STDMETHODIMP Filter::Pause() {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    if (!state) {
        if (input.IsConnected()) {
            auto hr = input.Active();
            if (FAILED(hr))
                return hr;
        }
        if (audio.IsConnected()) {
            auto hr = audio.Active();
            if (FAILED(hr))
                return hr;
        }
        {
            std::lock_guard<std::mutex> guard(audioMutex_);
            ++audioEpoch_;
            segmentRate_ = 1;
            flushing_ = false;
            audioEnding_ = false;
            eos_ = false;
            endpoint_ = 0;
            timingEstimated_ = false;
        }
        ResetTimeline();
        RefreshAudioRoute();
    }
    {
        std::lock_guard<std::mutex> guard(clockMutex_);
        StreamNowLocked();
        state = 1; // Freeze the anchor before the renderer can read another tick.
    }
    {
        CAutoLock guard(&lock_);
        m_State = State_Paused;
    }
    return StartWorkers();
}
STDMETHODIMP Filter::Run(REFERENCE_TIME start) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    if (!state) {
        auto hr = Pause();
        if (FAILED(hr))
            return hr;
    }
    {
        CAutoLock guard(&lock_);
        m_tStart = start;
        m_State = State_Running;
    }
    {
        std::lock_guard<std::mutex> guard(clockMutex_);
        runStart_ = start;
        qpcAnchor_ = static_cast<REFERENCE_TIME>(Nanoseconds() / 100);
        ComPtr<IReferenceClock> clock;
        GetSyncSource(&clock);
        REFERENCE_TIME raw = 0;
        const bool usable = clock && SUCCEEDED(clock->GetTime(&raw));
        // The host's Run origin is authoritative. A future origin holds the
        // frozen position until clock time catches up; it is not a clock fault.
        clockOffset_ = 0;
        clockLastRaw_ = raw;
        localClock_ = !usable;
        state = 2;
    }
    queueChanged_.notify_all();
    return S_OK;
}
STDMETHODIMP Filter::Stop() {
    if (Reentrant()) {
        if (state.exchange(0))
            RequestControl(2);
        return S_OK;
    }
    std::lock_guard<std::recursive_mutex> control(controlMutex);
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        state = 0;
        flushing_ = true;
        audioEnding_ = false;
        ++audioEpoch_;
        audioIdle_.notify_all();
    }
    DrainAudio();
    {
        std::lock_guard<std::recursive_mutex> boundary(audioBoundaryMutex_);
    }
    StopWorkers();
    if (input.IsConnected())
        input.Inactive();
    if (audio.IsConnected())
        audio.Inactive();
    ResetTimeline();
    {
        CAutoLock guard(&lock_);
        m_State = State_Stopped;
    }
    return S_OK;
}
HRESULT Filter::ReceiveAudio(IMediaSample* sample) noexcept {
    if (!sample)
        return E_POINTER;
    if (!state || flushing_)
        return S_FALSE;
    std::shared_ptr<AudioRoute> route;
    std::shared_ptr<analysis::Analyzer> analyzer;
    analysis::AudioFormat format;
    std::uint64_t receivedGeneration = 0;
    std::uint64_t receivedEpoch = 0;
    double playbackRate = 1;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        route = audioRoute_;
        analyzer = analyzer_;
        format = analysisFormat_;
        receivedGeneration = generation_.load();
        receivedEpoch = audioEpoch_;
        playbackRate = segmentRate_;
        if (!route || flushing_ || audioEnding_ || eos_ || !state)
            return S_FALSE;
        ++activeAudio_;
    }
    struct Exit {
        Filter* owner;
        Filter* previous;
        ~Exit() {
            streamingFilter = previous;
            std::lock_guard<std::mutex> guard(owner->audioMutex_);
            --owner->activeAudio_;
            owner->audioIdle_.notify_all();
        }
    } exit{this, streamingFilter};
    streamingFilter = this;
    if (!Paired(route->peer.Get(), &audio)) {
        audioResult_ = VFW_E_NOT_CONNECTED;
        return S_FALSE;
    }
    const auto length = sample->GetActualDataLength();
    if (length < 0 || length > sample->GetSize()) {
        audioResult_ = VFW_E_BUFFER_OVERFLOW;
        return S_FALSE;
    }
    AM_MEDIA_TYPE* attached = nullptr;
    auto typeResult = sample->GetMediaType(&attached);
    std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> attachedOwner(attached, &DeleteMediaType);
    if (FAILED(typeResult)) {
        audioResult_ = typeResult;
        return S_FALSE;
    }
    if (attached) {
        ALLOCATOR_PROPERTIES properties{};
        auto hr = route->outgoing->GetProperties(&properties);
        if (!ValidAudio(attached) || FAILED(hr) || length > properties.cbBuffer ||
            attached->lSampleSize > static_cast<ULONG>(properties.cbBuffer) ||
            route->peer->QueryAccept(attached) != S_OK) {
            audioResult_ = VFW_E_TYPE_NOT_ACCEPTED;
            return S_FALSE; // Host can inspect status and coordinate a larger-buffer reconnection.
        }
        HRESULT prepared = S_OK;
        CMediaType incoming(*attached, &prepared);
        if (FAILED(prepared)) {
            audioResult_ = prepared;
            return S_FALSE;
        }
        CMediaType outgoing(*attached, &prepared);
        if (FAILED(prepared)) {
            audioResult_ = prepared;
            return S_FALSE;
        }
        format = analysis::ParseAudioFormat(*attached);
        {
            CAutoLock guard(&lock_);
            input.TakeMediaType(incoming);
            audio.TakeMediaType(outgoing);
        }
        {
            std::lock_guard<std::mutex> guard(audioMutex_);
            analysisFormat_ = format;
        }
    }
    if (analyzer) {
        BYTE* bytes = nullptr;
        REFERENCE_TIME begin = 0, end = 0;
        const auto timing = sample->GetTime(&begin, &end);
        bool timed = SUCCEEDED(timing);
        if (timed && timing != S_OK && format.Supported()) {
            const auto duration = PcmDuration(length, format.rate, format.blockAlign, playbackRate);
            if ((!length || duration > 0) && begin <= std::numeric_limits<REFERENCE_TIME>::max() - duration)
                end = begin + duration;
            else
                timed = false;
        }
        if (!timed)
            begin = end = clockAnchor_.load();
        if (SUCCEEDED(sample->GetPointer(&bytes)))
            analyzer->Capture(bytes, static_cast<std::size_t>(length), format, begin, end, timed,
                              receivedGeneration);
    }
    HRESULT hr;
    if (route->incoming.Get() == route->outgoing.Get())
        hr = route->receiver->Receive(sample);
    else {
        ComPtr<IMediaSample> copy;
        hr = route->outgoing->GetBuffer(&copy, nullptr, nullptr, 0);
        if (SUCCEEDED(hr))
            hr = CopySample(sample, copy.Get());
        if (SUCCEEDED(hr) && !flushing_)
            hr = route->receiver->Receive(copy.Get());
        else if (flushing_)
            hr = S_FALSE;
    }
    if (hr == S_OK) {
        ++audioSamples_;
        audioBytes_ += static_cast<std::uint64_t>(length);
        REFERENCE_TIME begin = 0, end = 0;
        const auto timing = sample->GetTime(&begin, &end);
        const auto duration =
            format.Supported() ? PcmDuration(length, format.rate, format.blockAlign, playbackRate) : 0;
        const bool startOnly = timing == VFW_S_NO_STOP_TIME && format.Supported() &&
                               (!length || duration > 0) && begin <= INT64_MAX - duration;
        if (startOnly)
            end = begin + duration;
        const bool known = (timing == S_OK || startOnly) && end >= begin && begin >= -10000000000000000ll &&
                           end <= 10000000000000000ll;
        std::lock_guard<std::mutex> guard(audioMutex_);
        // A Receive entered before flush/seek/stop may return after the new
        // boundary. Its delivery count remains valid; its endpoint does not.
        if (receivedEpoch == audioEpoch_ && !flushing_ && state) {
            audioResult_ = S_OK;
            if (known) {
                endpoint_ = std::max(endpoint_.load(), std::max<REFERENCE_TIME>(0, end));
                if (startOnly)
                    timingEstimated_ = true;
            } else {
                const auto elapsed =
                    state == 2 ? std::max<REFERENCE_TIME>(
                                     0, SaturatingSubtract(static_cast<REFERENCE_TIME>(Nanoseconds() / 100),
                                                           qpcAnchor_.load()))
                               : 0;
                const auto estimate =
                    std::max<REFERENCE_TIME>(0, SaturatingAdd(clockAnchor_.load(), elapsed));
                endpoint_ = SaturatingAdd(std::max(endpoint_.load(), estimate), duration);
                timingEstimated_ = true;
            }
        }
    } else if (FAILED(hr) && !flushing_)
        audioResult_ = hr;
    return hr;
}
HRESULT Filter::BeginBoundary() noexcept {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    StreamingScope streaming(this);
    std::lock_guard<std::recursive_mutex> boundary(audioBoundaryMutex_);
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        flushing_ = true;
        audioEnding_ = false;
        ++audioEpoch_;
        ++generation_;
        audioIdle_.notify_all();
    }
    auto route = AudioSnapshot();
    auto hr = route ? route->peer->BeginFlush() : S_OK;
    RequestControl(1); // A blocked video renderer is flushed off the audio caller's thread.
    queueChanged_.notify_all();
    return hr;
}
HRESULT Filter::EndBoundary() noexcept {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    StreamingScope streaming(this);
    std::lock_guard<std::recursive_mutex> boundary(audioBoundaryMutex_);
    auto route = AudioSnapshot();
    auto hr = route ? route->peer->EndFlush() : S_OK;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        ++audioEpoch_;
        eos_ = false;
        segmentRate_ = 1;
        audioEnding_ = false;
        endpoint_ = 0;
        timingEstimated_ = false;
        flushing_ = !state;
        audioIdle_.notify_all();
    }
    ResetTimeline();
    RequestControl(1);
    return hr;
}
HRESULT Filter::Segment(REFERENCE_TIME start, REFERENCE_TIME stop, double rate) noexcept {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    StreamingScope streaming(this);
    if (!std::isfinite(rate) || rate <= 0 || stop < start)
        return E_INVALIDARG;
    std::lock_guard<std::recursive_mutex> boundary(audioBoundaryMutex_);
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        ++audioEpoch_;
        ++generation_;
        segmentRate_ = rate;
        eos_ = false;
        audioEnding_ = false;
        endpoint_ = 0;
        timingEstimated_ = false;
        audioIdle_.notify_all();
    }
    ResetTimeline();
    auto route = AudioSnapshot();
    auto hr = route ? route->peer->NewSegment(start, stop, rate) : S_OK;
    RequestControl(1);
    return hr;
}
HRESULT Filter::Eos() noexcept {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    std::uint64_t epoch = 0;
    {
        std::unique_lock<std::mutex> guard(audioMutex_);
        if (flushing_ || !state)
            return S_FALSE;
        if (eos_ || audioEnding_)
            return S_OK;
        audioEnding_ = true; // Reject new samples while preceding Receive calls drain.
        epoch = audioEpoch_;
        audioIdle_.wait(guard, [&] { return !activeAudio_ || epoch != audioEpoch_ || flushing_ || !state; });
    }
    // Never hold this boundary lock while waiting for Receive: BeginFlush must
    // remain able to release a blocked downstream audio call.
    std::lock_guard<std::recursive_mutex> boundary(audioBoundaryMutex_);
    std::shared_ptr<AudioRoute> route;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        if (epoch != audioEpoch_ || flushing_ || !state)
            return S_FALSE;
        eos_ = true;
        route = audioRoute_;
    }
    StreamingScope streaming(this);
    const auto hr = route ? route->peer->EndOfStream() : S_OK;
    queueChanged_.notify_all();
    return hr;
}
STDMETHODIMP Filter::SetSyncSource(IReferenceClock* clock) {
    if (Reentrant())
        return VFW_E_WRONG_STATE;
    StreamingScope streaming(this);
    std::lock_guard<std::mutex> guard(clockMutex_);
    const auto current = StreamNowLocked();
    const auto qpc = static_cast<REFERENCE_TIME>(Nanoseconds() / 100);
    auto hr = CBaseFilter::SetSyncSource(clock);
    if (FAILED(hr))
        return hr;
    REFERENCE_TIME now = 0;
    const bool usable = clock && SUCCEEDED(clock->GetTime(&now));
    clockOffset_ = usable ? SaturatingSubtract(current, SaturatingSubtract(now, runStart_.load())) : 0;
    clockLastRaw_ = now;
    clockAnchor_ = current;
    qpcAnchor_ = qpc;
    localClock_ = !usable;
    return S_OK;
}
REFERENCE_TIME Filter::StreamNow() noexcept {
    std::lock_guard<std::mutex> guard(clockMutex_);
    return StreamNowLocked();
}
REFERENCE_TIME Filter::StreamNowLocked() noexcept {
    StreamingScope streaming(this);
    if (state != 2)
        return clockAnchor_;
    ComPtr<IReferenceClock> clock;
    GetSyncSource(&clock); // CBaseFilter protects reference replacement with its lock.
    REFERENCE_TIME now = 0;
    const auto qpc = static_cast<REFERENCE_TIME>(Nanoseconds() / 100);
    const auto continuation = std::max<REFERENCE_TIME>(
        0, SaturatingAdd(clockAnchor_.load(),
                         std::max<REFERENCE_TIME>(0, SaturatingSubtract(qpc, qpcAnchor_.load()))));
    if (clock && SUCCEEDED(clock->GetTime(&now))) {
        const bool reversed = now < clockLastRaw_;
        clockLastRaw_ = now;
        const auto relative = SaturatingSubtract(now, runStart_.load());
        now = std::max<REFERENCE_TIME>(0, SaturatingAdd(relative, clockOffset_));
        if (localClock_ || reversed) {
            clockOffset_ = SaturatingSubtract(continuation, relative);
            now = continuation;
        }
        now = std::max(now, clockAnchor_.load());
        clockAnchor_ = now;
        qpcAnchor_ = qpc;
        localClock_ = false;
        return now;
    }
    localClock_ = true;
    clockAnchor_ = continuation;
    qpcAnchor_ = qpc;
    return continuation;
}
void Filter::ResetTimeline() noexcept {
    StreamingScope streaming(this);
    std::lock_guard<std::mutex> guard(clockMutex_);
    clockAnchor_ = 0;
    qpcAnchor_ = static_cast<REFERENCE_TIME>(Nanoseconds() / 100);
    ComPtr<IReferenceClock> clock;
    GetSyncSource(&clock);
    REFERENCE_TIME raw = 0;
    const bool usable = clock && SUCCEEDED(clock->GetTime(&raw));
    clockOffset_ = usable ? SaturatingSubtract(0, SaturatingSubtract(raw, runStart_.load())) : 0;
    clockLastRaw_ = raw;
    localClock_ = !usable;
}
#ifdef ZP_TESTING
STDMETHODIMP Filter::InjectFault(std::uint32_t kind) {
    if (kind == 8) {
        faults_.fetch_and(~64u);
        return S_OK;
    }
    if (kind < 1 || kind > 7)
        return E_INVALIDARG;
    faults_.fetch_or(1u << (kind - 1));
    if (kind == 3 && state)
        RequestControl(1);
    queueChanged_.notify_all();
    return S_OK;
}
STDMETHODIMP Filter::ProbeAnalysis(std::int64_t time, std::uint32_t* mode, std::int64_t* analyzedThrough,
                                   float* rms) {
    if (!mode || !analyzedThrough || !rms)
        return E_POINTER;
    std::shared_ptr<analysis::Analyzer> engine;
    {
        std::lock_guard<std::mutex> guard(audioMutex_);
        engine = analyzer_;
    }
    if (!engine)
        return S_FALSE;
    const auto features = engine->At(time, 1, generation_.load());
    *mode = static_cast<std::uint32_t>(features.mode);
    *analyzedThrough = features.analyzedThrough;
    *rms = features.rmsLeft;
    return S_OK;
}
STDMETHODIMP Filter::ProbeTiming(std::int64_t* time, std::int64_t* endpoint, std::uint64_t* epoch) {
    if (!time || !endpoint || !epoch)
        return E_POINTER;
    *time = StreamNow();
    std::lock_guard<std::mutex> guard(audioMutex_);
    *endpoint = endpoint_;
    *epoch = audioEpoch_;
    return S_OK;
}
#endif
void Filter::RenderLoop(std::shared_ptr<VideoSession> session) noexcept {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    streamingFilter = this;
    auto config = session->config;
    try {
        auto prepared = std::move(session->preparedGpu);
        GpuScene fresh;
        GpuScene& gpu = prepared ? *prepared : fresh;
        CpuScene cpu;
        analysis::FeatureSmoother smoother;
        auto currentStride = session->stride, currentBytes = session->bytes;
        bool currentBottomUp = session->bottomUp;
        auto currentMediaType = session->mediaType;
        auto cpuConfig = CpuConfiguration(config);
        bool viewportProbe = false, probeSubmitted = false;
        LONG sampleCapacity = LONG_MAX;
        ALLOCATOR_PROPERTIES pool{};
        session->allocator->GetProperties(&pool);
        bool surfaceResize = false, peerResized = false;
        ZPAudVizConfiguration previousConfig{};
        std::shared_ptr<const CMediaType> previousType;
        uint64_t seenViewport = 0;
        auto ceiling = config;
        {
            CAutoLock guard(&lock_);
            if (!viewportMode_) {
                ceiling = fixedConfiguration_;
            } else if (connectedViewport_ && config.viewportWidth == viewportWidth_ && config.viewportHeight == viewportHeight_ &&
                       config.resolutionLimit == viewportLimit_) {
                // A seek can restart workers on an already reduced connection.
                ApplyViewport(ceiling);
                seenViewport = viewportRevision_;
            }
        }
        AdaptiveResolution adaptive;
        OutputSize nextSize{};
        const double periodNs = 1e9 * config.fpsDenominator / config.fpsNumerator;
        uint64_t readbackCost = 0;
        bool downstreamWait = false;
        bool automatic = autoResolution_.load(), resizeDeclined = false;
        bool restoreSize = !automatic && (config.width != ceiling.width || config.height != ceiling.height);
        bool discontinuous = true;
        const auto rememberLayout = [&](const AM_MEDIA_TYPE* attached) -> HRESULT {
            if (!attached) return S_OK;
            HRESULT hr = S_OK;
            auto next = std::make_shared<CMediaType>(*attached, &hr);
            if (SUCCEEDED(hr) && !viewportProbe) hr = video.RememberMediaType(*next);
            if (SUCCEEDED(hr)) currentMediaType = std::move(next);
            return hr;
        };
        // Keep the existing allocator. A smaller RGB32 picture can travel in a
        // larger sample, but only after the renderer accepts the new media type.
        const auto selectSize = [&](bool cpuSize) -> HRESULT {
            const auto& desired = cpuSize ? cpuConfig : config;
            preferCpuSize_ = cpuSize;
            if (VideoLayout(*currentMediaType, desired, currentStride, currentBottomUp, currentBytes))
                return S_OK;
            ALLOCATOR_PROPERTIES props{};
            HRESULT hr = session->allocator->GetProperties(&props);
            if (FAILED(hr)) return hr;
            const unsigned bytes = desired.width * desired.height * 4;
            if (props.cbBuffer < static_cast<LONG>(bytes) && !surfaceResize) return VFW_E_BUFFER_OVERFLOW;
            const int index = (currentMediaType->formattype == FORMAT_VideoInfo2 ? 0 : 2) + (currentBottomUp ? 0 : 1);
            auto next = std::make_shared<CMediaType>();
            // Keep the display aspect stable through rounding of the smaller raster.
            hr = MakeVideoType(index, next.get(), desired, ceiling.width, ceiling.height);
            if (FAILED(hr)) return hr;
            ComPtr<IPinConnection> dynamic;
            hr = session->peer.As(&dynamic);
            if (SUCCEEDED(hr)) hr = dynamic->DynamicQueryAccept(next.get());
            if (hr == E_NOINTERFACE || hr == E_NOTIMPL) hr = session->peer->QueryAccept(next.get());
            if (hr != S_OK) return FAILED(hr) ? hr : VFW_E_TYPE_NOT_ACCEPTED;
            currentMediaType = std::move(next);
            currentBottomUp = !(index % 2);
            currentStride = desired.width * 4;
            currentBytes = bytes;
            if (!viewportProbe) discontinuous = true;
            return S_OK;
        };
        unsigned recoveries = 0;
        bool cpuMode = false;
        std::uint64_t cpuSeed = config.seed, cpuSerial = UINT64_MAX;
        std::uint64_t seenEffectSerial = 0;
        auto useCpu = [&]() {
            adaptive = {};
            nextSize = {};
            readbackCost = 0;
            gpu = GpuScene{};
            auto fallbackConfig = config;
            fallbackConfig.seed = effects_.Snapshot(config.seed).seed;
            cpuSeed = fallbackConfig.seed;
            cpuSerial = UINT64_MAX;
            auto result = selectSize(true);
            if (SUCCEEDED(result)) result = cpu.Initialize(fallbackConfig);
            else reconnectRequired_ = true;
            cpuMode = SUCCEEDED(result);
            degraded_ = true;
            renderMode_ = cpuMode ? 2 : 0;
            if (FAILED(result)) {
                videoResult_ = result;
                suspended_ = true;
            }
            return cpuMode;
        };
        auto recover = [&](HRESULT failure) {
            videoResult_ = failure;
            ++generation_;
            gpu = GpuScene{}; // Only this worker owns GPU resources.
            if (recoveries++ < 2 && SUCCEEDED(gpu.Initialize(config.width, config.height, config.seed))) {
                renderMode_ = 1;
                return true;
            }
            return useCpu();
        };
        auto hr = session->preparedGpuResult;
        if (hr == S_FALSE) hr = gpu.Initialize(config.width, config.height, config.seed);
#ifdef ZP_TESTING
        if (faults_.fetch_and(~1u) & 1u)
            hr = DXGI_ERROR_UNSUPPORTED;
#endif
        if (SUCCEEDED(hr)) hr = selectSize(false);
        if (FAILED(hr)) {
            videoResult_ = hr;
            useCpu();
        } else {
            renderMode_ = 1;
            degraded_ = false;
        }
        std::uint64_t frameIndex = 0, seenGeneration = 0;
        uint64_t probeFrame = 0, probeGeneration = 0;
        unsigned prerollFrames = 0;
        REFERENCE_TIME preparation = 166667;
        auto resizeScene = [&]() {
            return cpuMode ? cpu.Resize(config) : gpu.Resize(config.width, config.height);
        };
        // Some renderers expose fixed-size surfaces through GetBuffer even when
        // GetProperties advertises a larger pool. Change those surfaces using
        // DirectShow's running ReceiveConnection protocol on the same pin.
        auto resizePeer = [&](const CMediaType& type, bool& changed) {
            auto proposal = cpuMode ? CpuConfiguration(config) : config;
            video.SetSizeProposal(&proposal);
            auto result = session->peer->ReceiveConnection(&video, &type);
            changed = result == S_OK;
            if (changed) result = session->receiver->NotifyAllocator(session->allocator.Get(), FALSE);
            video.SetSizeProposal(nullptr);
            // ReceiveConnection commits immediately. A Stop/seek between this call
            // and the first new sample must restart with the renderer's actual type.
            if (result == S_OK) result = video.RememberMediaType(type, &proposal);
            if (result == S_OK) {
                CAutoLock guard(&lock_);
                AcceptSize(config);
                connectedCpuSize_ = cpuMode;
            }
            return result;
        };
        auto restoreLayout = [&]() {
            config = previousConfig;
            cpuConfig = CpuConfiguration(config);
            currentMediaType = previousType;
            VideoLayout(*currentMediaType, cpuMode ? cpuConfig : config, currentStride, currentBottomUp, currentBytes);
            HRESULT result = S_OK;
            if (peerResized) result = resizePeer(*previousType, peerResized);
            surfaceResize = peerResized = viewportProbe = probeSubmitted = false;
            return result == S_OK ? S_OK : (FAILED(result) ? result : VFW_E_TYPE_NOT_ACCEPTED);
        };
        while (!stopping_ && !suspended_) {
#ifdef ZP_TESTING
            const auto fault = faults_.fetch_and(~(1u | 2u | 16u | 32u));
            if (fault & 32u)
                gpu.FailNextPreparation();
            if (fault & 16u)
                throw std::runtime_error("injected worker exception");
            if (fault & 1u) {
                videoResult_ = DXGI_ERROR_UNSUPPORTED;
                if (!useCpu())
                    break;
            }
            if ((fault & 2u) && !cpuMode) {
                if (!recover(DXGI_ERROR_DEVICE_REMOVED))
                    break;
            }
#endif
            const auto gen = generation_.load();
            const bool enabled = autoResolution_.load();
            if (enabled != automatic) {
                automatic = enabled;
                restoreSize = !enabled;
                resizeDeclined = false;
                adaptive = {};
                nextSize = {};
            }
            if (state != 2 || flushing_) adaptive.ResetWindow();
            const auto effectRequest = effects_.Snapshot(config.seed);
            if (effectRequest.serial != seenEffectSerial) {
                adaptive = {};
                nextSize = {};
                seenEffectSerial = effectRequest.serial;
                prerollFrames = 0; // Permit bounded preparation on a paused graph.
            }
            if (gen != seenGeneration) {
                adaptive.ResetWindow();
                nextSize = {};
                seenGeneration = gen;
                frameIndex = 0;
                prerollFrames = 0;
                discontinuous = true;
                smoother.Reset();
            }
            if (flushing_) {
                std::unique_lock<std::mutex> guard(queueMutex_);
                queueChanged_.wait_for(guard, std::chrono::milliseconds(2));
                continue;
            }
            {
                std::unique_lock<std::mutex> guard(queueMutex_);
                if (queue_.size() >= 2) {
                    downstreamWait = true;
                    queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
                    continue;
                }
            }
            GpuScene::ReadyFrame ready{};
            D3D11_MAPPED_SUBRESOURCE mapped{};
            hr = cpuMode ? S_FALSE : gpu.TryRead(ready, mapped);
            if (hr == S_OK) {
                bool consumed = true;
                if (ready.generation == gen && !flushing_ && (!eos_ || ready.start < endpoint_)) {
                    if (eos_)
                        ready.stop = std::min(ready.stop, endpoint_.load());
                    ComPtr<IMediaSample> sample;
                    auto acquire = session->allocator->GetBuffer(&sample, nullptr, nullptr, AM_GBF_NOWAIT);
                    if (SUCCEEDED(acquire)) {
                        readbackNs_ += ready.elapsedNs;
                        preparation = std::clamp<REFERENCE_TIME>(
                            (preparation * 7 + static_cast<REFERENCE_TIME>(ready.elapsedNs / 100)) / 8,
                            166667, 800000);
                        BYTE* pixels = nullptr;
                        sampleCapacity = sample->GetSize();
                        acquire = sample->GetPointer(&pixels);
                        const auto row = config.width * 4u;
                        auto stride = currentStride, bytes = currentBytes;
                        bool bottomUp = currentBottomUp;
                        AM_MEDIA_TYPE* attached = nullptr;
                        if (SUCCEEDED(acquire))
                            acquire = sample->GetMediaType(&attached);
                        std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> attachedOwner(
                            attached, &DeleteMediaType);
                        if (attached && !VideoLayout(*attached, config, stride, bottomUp, bytes))
                            acquire = VFW_E_TYPE_NOT_ACCEPTED;
                        if (SUCCEEDED(acquire))
                            acquire = rememberLayout(attached);
                        if (SUCCEEDED(acquire) && pixels && sample->GetSize() >= static_cast<LONG>(bytes) &&
                            mapped.RowPitch >= row) {
                            currentStride = stride;
                            currentBytes = bytes;
                            currentBottomUp = bottomUp;
                            const auto begin = Nanoseconds();
                            const auto* source = static_cast<const BYTE*>(mapped.pData);
                            if (!bottomUp && stride == row && mapped.RowPitch == row) {
                                // MPC-VR's native 4K layout is tightly packed. A single
                                // large transfer lets the CRT choose its streaming copy.
                                std::memcpy(pixels, source, size_t(row) * config.height);
                            } else {
                                for (std::uint32_t y = 0; y < config.height; ++y) {
                                    auto* target = pixels + size_t(bottomUp ? config.height - 1 - y : y) * stride;
                                    std::memcpy(target, source + size_t(y) * mapped.RowPitch, row);
                                    if (stride > row)
                                        std::memset(target + row, 0, stride - row);
                                }
                            }
                            const auto copy = Nanoseconds() - begin;
                            copyNs_ += copy;
                            readbackCost = copy + (downstreamWait ? 0 : ready.elapsedNs);
                            sample->SetActualDataLength(bytes);
                            sample->SetTime(&ready.start, &ready.stop);
                            sample->SetSyncPoint(TRUE);
                            sample->SetDiscontinuity(discontinuous);
                            std::lock_guard<std::mutex> guard(queueMutex_);
                            if (!flushing_ && gen == generation_ && queue_.size() < 2) {
                                queue_.push_back({sample, gen, currentMediaType, config, cpuMode, viewportProbe});
                                maxQueue_ = std::max<std::uint64_t>(maxQueue_, queue_.size());
                                discontinuous = false;
                                queueChanged_.notify_all();
                            } else {
                                if (viewportProbe) session->viewportReply = S_FALSE;
                                ++dropped_;
                            }
                        } else {
                            const HRESULT failure = FAILED(acquire) ? acquire : VFW_E_BUFFER_OVERFLOW;
                            if (viewportProbe) session->viewportReply = failure;
                            else {
                                ++dropped_;
                                videoResult_ = failure;
                                reconnectRequired_ = suspended_ = true;
                            }
                        }
                    } else if (acquire == VFW_E_TIMEOUT && !stopping_ && !flushing_) {
                        downstreamWait = true;
                        consumed = false;
                    } else {
                        ++dropped_;
                        if (viewportProbe) session->viewportReply = acquire;
                        if (!stopping_ && !flushing_)
                            videoResult_ = acquire;
                    }
                } else if (viewportProbe) {
                    // No sample will reach DeliveryLoop to acknowledge this layout.
                    session->viewportReply = S_FALSE;
                }
                gpu.Unmap(ready.slot, consumed);
            } else if (FAILED(hr)) {
                if (viewportProbe && probeSubmitted) session->viewportReply = hr;
                if (!recover(hr))
                    break;
                continue;
            } else if (!cpuMode)
                ++readbackBusy_;
            if (viewportProbe && probeSubmitted) {
                const HRESULT reply = session->viewportReply.load();
                if (reply == E_PENDING) {
                    std::unique_lock<std::mutex> guard(queueMutex_);
                    queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
                    continue;
                }
                if (reply != S_OK) {
                    resizeDeclined = true;
                    videoResult_ = FAILED(reply) ? reply : VFW_E_TYPE_NOT_ACCEPTED;
                    hr = restoreLayout();
                    if (SUCCEEDED(hr)) hr = resizeScene();
                    if (FAILED(hr)) {
                        videoResult_ = hr;
                        reconnectRequired_ = suspended_ = true;
                        break;
                    }
                    if (gen == probeGeneration) frameIndex = probeFrame;
                    prerollFrames = 0;
                }
                surfaceResize = peerResized = viewportProbe = probeSubmitted = false;
            }
            // User resizes take precedence. Use the same one-frame handshake for
            // load changes, including hosts that never send a viewport size.
            if (state == 2 && !viewportProbe && !eos_ && GetTickCount64() >= viewportDue_ &&
                (viewportRevision_.load() != seenViewport || nextSize.width || restoreSize)) {
                auto desired = ceiling;
                uint64_t revision;
                {
                    CAutoLock guard(&lock_);
                    if (GetTickCount64() < viewportDue_) continue;
                    revision = viewportRevision_;
                    if (revision != seenViewport) {
                        ApplyViewport(desired);
                    } else if (nextSize.width && !restoreSize) {
                        const auto full = cpuMode ? CpuConfiguration(ceiling) : ceiling;
                        if (nextSize.width != full.width || nextSize.height != full.height) {
                            desired.width = nextSize.width;
                            desired.height = nextSize.height;
                        }
                    }
                }
                if (!cpuMode && gpu.HasPending()) {
                    // Finish old readbacks with their original layout before replacing the surfaces.
                    gpu.Flush();
                    std::unique_lock<std::mutex> guard(queueMutex_);
                    queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
                    continue;
                }
                const auto wire = cpuMode ? CpuConfiguration(desired) : desired;
                const bool resizeSurfaces = sampleCapacity < pool.cbBuffer ||
                    sampleCapacity < static_cast<LONG>(wire.width * wire.height * 4);
                if (resizeSurfaces) {
                    std::unique_lock<std::mutex> guard(queueMutex_);
                    if (!queue_.empty() || inFlight_) {
                        queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
                        continue;
                    }
                }
                if (revision != seenViewport) {
                    ceiling = desired;
                    seenViewport = revision;
                    resizeDeclined = false;
                    adaptive = {};
                }
                nextSize = {};
                restoreSize = false;
                adaptive.ResetWindow();
                readbackCost = 0;
                {
                    unsigned stride, bytes;
                    bool bottomUp;
                    if (VideoLayout(*currentMediaType, wire, stride, bottomUp, bytes) &&
                        (!cpuMode || (config.width == desired.width && config.height == desired.height))) {
                        config = desired;
                        cpuConfig = CpuConfiguration(config);
                        CAutoLock guard(&lock_);
                        AcceptSize(config);
                    } else {
                        previousConfig = config;
                        previousType = currentMediaType;
                        config = desired;
                        cpuConfig = CpuConfiguration(config);
                        viewportProbe = true;
                        session->viewportReply = E_PENDING;
                        surfaceResize = resizeSurfaces;
                        hr = selectSize(cpuMode);
                        if (SUCCEEDED(hr)) hr = resizeScene();
                        const bool sceneResized = SUCCEEDED(hr);
                        if (sceneResized && surfaceResize) {
                            hr = resizePeer(*currentMediaType, peerResized);
                        }
                        if (hr != S_OK) {
                            resizeDeclined = true;
                            videoResult_ = FAILED(hr) ? hr : VFW_E_TYPE_NOT_ACCEPTED;
                            hr = restoreLayout();
                            if (SUCCEEDED(hr) && sceneResized) hr = resizeScene();
                            if (FAILED(hr)) {
                                videoResult_ = hr;
                                reconnectRequired_ = suspended_ = true;
                                break;
                            }
                        } else {
                            prerollFrames = 0;
                        }
                    }
                }
            }
            const bool running = state == 2;
            const auto now = StreamNow();
            if (suspended_)
                break;
            if (running && frameIndex > 0) {
                // Keep the current presentation interval. A short scheduling
                // delay must not discard the entire 100 ms preparation window.
                const auto current = FrameIndex(now, config.fpsNumerator, config.fpsDenominator);
                if (current > frameIndex) {
                    dropped_ += current - frameIndex;
                    frameIndex = current;
                    discontinuous = true;
                }
            }
            auto begin = FrameTime(frameIndex, config.fpsNumerator, config.fpsDenominator);
            auto end = FrameTime(frameIndex + 1, config.fpsNumerator, config.fpsDenominator);
            if (eos_ && begin >= endpoint_) {
                if (!cpuMode)
                    gpu.Flush();
                if (cpuMode || !gpu.HasPending()) {
                    renderDone_ = true;
                    queueChanged_.notify_all();
                }
            } else if (!renderDone_ && ((!running && prerollFrames < 3) ||
                                        (running && begin <= SaturatingAdd(now, 1000000)))) {
                if (eos_)
                    end = std::min(end, endpoint_.load());
                auto features = session->analyzer ? session->analyzer->At(begin, config.seed, gen)
                                                  : analysis::Synthetic(begin, config.seed);
                const auto effectTime = running ? begin : now;
                std::optional<analysis::PcmWindow> pcm;
                if (!cpuMode && session->analyzer && (effects::IsProjectM(effectRequest.id) ||
                                                      effects::IsProjectM(gpu.EffectStatus().activeId)))
                    pcm = session->analyzer->PcmAt(effectTime, gen);
                const bool waitingForPcm = pcm && pcm->real && double(effectTime) - pcm->lastTime > 1000 &&
                                           double(begin) - now > preparation;
                if (running && (waitingForPcm || analysis::AwaitFeatureWindow(features, begin, now, preparation))) {
                    std::unique_lock<std::mutex> guard(queueMutex_);
                    queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
                    continue;
                }
                features = smoother.Apply(features);
                analysisMode_ = static_cast<std::uint32_t>(features.mode);
                const auto renderStart = Nanoseconds();
#ifdef ZP_TESTING
                // Inject pixel-proportional work on the video worker only.
                if ((fault & 64u) && running) {
                    const auto& wire = cpuMode ? cpuConfig : config;
                    const double pixels = double(wire.width) * wire.height / (320 * 180);
                    Sleep(unsigned(std::min(100.0, pixels * 1.5 * periodNs / 1e6)));
                }
#endif
                const auto step = cpuMode && !automatic ? std::max<std::uint64_t>(
                                                1, (config.fpsNumerator + 15ull * config.fpsDenominator - 1) /
                                                       (15ull * config.fpsDenominator))
                                          : 1;
                if (cpuMode) {
                    if (cpuSerial != effectRequest.serial) {
                        if (cpuSeed != effectRequest.seed || effectRequest.reset) {
                            auto fallbackConfig = config;
                            fallbackConfig.seed = effectRequest.seed;
                            const auto initialized = cpu.Initialize(fallbackConfig);
                            if (FAILED(initialized)) {
                                videoResult_ = initialized;
                                suspended_ = true;
                                break;
                            }
                            cpuSeed = effectRequest.seed;
                        }
                        cpuSerial = effectRequest.serial;
                    }
                    SceneTuning tuning;
                    if (effectRequest.custom && effectRequest.id == ZP_EFFECT_RIBBON) {
                        const float palettes[] = {0, 0.7f, -0.7f};
                        tuning = {
                            effectRequest.values[0],
                            std::clamp(
                                effectRequest.values[1] +
                                    palettes[std::min(2u, static_cast<unsigned>(effectRequest.values[2]))],
                                -1.0f, 1.0f)};
                    }
                    cpu.SetTuning(tuning);
                    end = FrameTime(frameIndex + step, config.fpsNumerator, config.fpsDenominator);
                    if (eos_)
                        end = std::min(end, endpoint_.load());
                    ComPtr<IMediaSample> sample;
                    hr = session->allocator->GetBuffer(&sample, nullptr, nullptr, AM_GBF_NOWAIT);
                    if (SUCCEEDED(hr)) {
                        BYTE* pixels = nullptr;
                        sampleCapacity = sample->GetSize();
                        hr = sample->GetPointer(&pixels);
                        auto stride = currentStride, bytes = currentBytes;
                        bool bottomUp = currentBottomUp;
                        AM_MEDIA_TYPE* attached = nullptr;
                        if (SUCCEEDED(hr))
                            hr = sample->GetMediaType(&attached);
                        std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> attachedOwner(
                            attached, &DeleteMediaType);
                        if (attached && !VideoLayout(*attached, cpuConfig, stride, bottomUp, bytes))
                            hr = VFW_E_TYPE_NOT_ACCEPTED;
                        if (SUCCEEDED(hr))
                            hr = rememberLayout(attached);
                        if (SUCCEEDED(hr) && pixels && sample->GetSize() >= static_cast<LONG>(bytes)) {
                            currentStride = stride;
                            currentBytes = bytes;
                            currentBottomUp = bottomUp;
                            cpu.Render(running ? begin : now, pixels, stride, bottomUp, features, gen);
                            effects_.Publish({ZP_EFFECT_RIBBON, ZP_EFFECT_LOW, 0, 1, videoResult_.load(),
                                              effectRequest.serial, running ? begin : now, true});
                            hr = S_OK;
                            sample->SetActualDataLength(bytes);
                            sample->SetTime(&begin, &end);
                            sample->SetSyncPoint(TRUE);
                            sample->SetDiscontinuity(discontinuous);
                            std::lock_guard<std::mutex> guard(queueMutex_);
                            if (!flushing_ && !stopping_ && gen == generation_ && queue_.size() < 2) {
                                queue_.push_back({sample, gen, currentMediaType, config, cpuMode, viewportProbe});
                                maxQueue_ = std::max<std::uint64_t>(maxQueue_, queue_.size());
                                discontinuous = false;
                                queueChanged_.notify_all();
                            } else if (viewportProbe) {
                                session->viewportReply = S_FALSE;
                            }
                        } else {
                            hr = FAILED(hr) ? hr : VFW_E_BUFFER_OVERFLOW;
                            if (viewportProbe) {
                                probeFrame = frameIndex;
                                probeGeneration = gen;
                                probeSubmitted = true;
                                session->viewportReply = hr;
                                continue;
                            }
                            videoResult_ = hr;
                            suspended_ = true;
                            reconnectRequired_ = true;
                            break;
                        }
                    }
                } else {
                    hr = gpu.RequestEffect(effectRequest, &effects_);
                    // Removal can retire a script between Snapshot and this lookup.
                    // Retry the newest request without treating that race as a device fault.
                    if (FAILED(hr) && !effects_.Current(effectRequest.serial)) continue;
                    if (SUCCEEDED(hr)) {
                        // When reduced, flush each frame so batching latency does
                        // not hide spare capacity from the recovery decision.
                        const bool reduced = config.width != ceiling.width || config.height != ceiling.height;
                        hr = gpu.Submit(begin, end, gen, viewportProbe || !running || eos_ || reduced,
                                        features, effectTime, !running, pcm ? &*pcm : nullptr);
                    }
                    if (hr == S_OK || hr == S_FALSE)
                        effects_.Publish(gpu.EffectStatus()); // Include preparation before the first frame.
                }
                if (hr == S_OK) {
                    if (automatic && running && !viewportProbe && !resizeDeclined && !eos_ &&
                        viewportRevision_ == seenViewport && GetTickCount64() >= viewportDue_ &&
                        (cpuMode || !gpu.EffectStatus().preparing)) {
                        const auto& wire = cpuMode ? cpuConfig : config;
                        const auto full = cpuMode ? CpuConfiguration(ceiling) : ceiling;
                        const auto completed = Nanoseconds();
                        nextSize = adaptive.Observe(frameIndex, completed, completed - renderStart + readbackCost,
                                                    periodNs, {wire.width, wire.height}, {full.width, full.height},
                                                    downstreamWait, cpuMode);
                    } else {
                        adaptive.ResetWindow();
                    }
                    downstreamWait = false;
                    probeSubmitted = viewportProbe;
                    if (viewportProbe) {
                        probeFrame = frameIndex;
                        probeGeneration = gen;
                    }
                    ++generated_;
                    frameIndex += step;
                    ++prerollFrames;
                } else if (hr == VFW_E_TIMEOUT) {
                    downstreamWait = true;
                } else if (FAILED(hr)) {
                    if (stopping_ || flushing_)
                        break;
                    if (cpuMode || !recover(hr)) {
                        videoResult_ = hr;
                        suspended_ = true;
                        break;
                    }
                }
            }
            std::unique_lock<std::mutex> guard(queueMutex_);
            queueChanged_.wait_for(guard, std::chrono::milliseconds(1));
        }
    } catch (...) {
        videoResult_ = E_UNEXPECTED;
        suspended_ = true;
    }
    effects_.Inactive();
    renderAlive_ = false;
    renderDone_ = true;
    queueChanged_.notify_all();
    streamingFilter = nullptr;
    if (SUCCEEDED(com))
        CoUninitialize();
}
void Filter::DeliveryLoop(std::shared_ptr<VideoSession> session) noexcept {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    streamingFilter = this;
    try {
        if (Paired(session->peer.Get(), &video))
            session->peer->NewSegment(0, MAXLONGLONG, 1.0);
        unsigned failures = 0;
        std::shared_ptr<const CMediaType> deliveredMediaType;
        while (!stopping_) {
            if (!Paired(session->peer.Get(), &video)) {
                videoResult_ = VFW_E_NOT_CONNECTED;
                suspended_ = true;
                reconnectRequired_ = true;
                break;
            }
            if (session->peerFilter) {
                FILTER_STATE peerState = State_Stopped;
                session->peerFilter->GetState(0, &peerState);
                if (peerState == State_Stopped) {
                    std::unique_lock<std::mutex> guard(queueMutex_);
                    queueChanged_.wait_for(guard, std::chrono::milliseconds(5));
                    continue;
                }
            }
            Frame frame{};
            bool sendEos = false;
            {
                std::unique_lock<std::mutex> guard(queueMutex_);
                queueChanged_.wait_for(guard, std::chrono::milliseconds(5), [this] {
                    return stopping_ ||
                           (!flushing_ &&
                            (!queue_.empty() || ((eos_ || suspended_) && renderDone_ && !videoEosSent_)));
                });
                if (stopping_)
                    break;
                if (flushing_)
                    continue;
                if (!queue_.empty()) {
                    frame = std::move(queue_.front());
                    queue_.pop_front();
                    if (frame.generation != generation_) {
                        if (frame.viewportProbe) session->viewportReply = S_FALSE;
                        ++dropped_;
                        continue;
                    }
                    if (eos_) {
                        REFERENCE_TIME start = 0, stop = 0;
                        auto endpoint = endpoint_.load();
                        if (frame.sample->GetTime(&start, &stop) != S_OK || start >= endpoint) {
                            if (frame.viewportProbe) session->viewportReply = S_FALSE;
                            ++dropped_;
                            continue;
                        }
                        if (stop > endpoint)
                            frame.sample->SetTime(&start, &endpoint);
                    }
                } else if ((eos_ || suspended_) && renderDone_ && !videoEosSent_) {
                    videoEosSent_ = true;
                    sendEos = true;
                } else
                    continue;
                inFlight_ = true;
            }
            // Captured COM references remain valid across one-sided peer disconnects.
            // Never hold a pin/control lock across a third-party Receive call.
            HRESULT hr = S_OK;
            // The sample carrying a renderer's type request can be dropped by
            // a seek/flush or rejected by Receive. Replay the immutable layout
            // associated with the next frame until a sample is accepted. A new
            // delivery worker also announces its first frame's actual layout.
            const bool announce = !sendEos && frame.mediaType &&
                (!deliveredMediaType || *frame.mediaType != *deliveredMediaType);
            bool sizeChange = false;
            if (announce) {
                unsigned stride, bytes;
                bool bottomUp;
                const auto& previous = deliveredMediaType ? deliveredMediaType : session->mediaType;
                const auto wire = frame.cpu ? CpuConfiguration(frame.config) : frame.config;
                sizeChange = !VideoLayout(*previous, wire, stride, bottomUp, bytes);
                CMediaType announcement(*frame.mediaType, &hr);
                if (SUCCEEDED(hr))
                    hr = frame.sample->SetMediaType(&announcement);
            }
#ifdef ZP_TESTING
            if (faults_.fetch_and(~8u) & 8u)
                hr = E_FAIL;
#endif
            if (SUCCEEDED(hr))
                hr = sendEos ? session->peer->EndOfStream() : session->receiver->Receive(frame.sample.Get());
            if (hr == S_OK && !sendEos) {
                if (announce) {
                    const auto accepted = frame.cpu ? CpuConfiguration(frame.config) : frame.config;
                    hr = video.RememberMediaType(*frame.mediaType, &accepted);
                    if (FAILED(hr)) {
                        suspended_ = true;
                        reconnectRequired_ = true;
                        videoResult_ = hr;
                    } else {
                        connectedCpuSize_ = frame.cpu;
                    }
                }
                if (frame.viewportProbe && SUCCEEDED(hr)) {
                    CAutoLock guard(&lock_);
                    if (!frame.cpu) videoResult_ = S_OK;
                    AcceptSize(frame.config);
                }
                deliveredMediaType = frame.mediaType;
                ++delivered_;
                failures = 0;
            } else if (!frame.viewportProbe && (FAILED(hr) || (announce && hr == S_FALSE && !flushing_ && !stopping_))) {
                videoResult_ = FAILED(hr) ? hr : VFW_E_TYPE_NOT_ACCEPTED;
                if (!sendEos)
                    ++dropped_;
                ++failures;
                if (sizeChange || failures >= 5 || hr == VFW_E_NOT_CONNECTED || hr == VFW_E_WRONG_STATE) {
                    suspended_ = true;
                    reconnectRequired_ = true;
                }
            }
            if (frame.viewportProbe) session->viewportReply = hr;
            {
                std::lock_guard<std::mutex> guard(queueMutex_);
                inFlight_ = false;
            }
            queueChanged_.notify_all();
        }
    } catch (...) {
        videoResult_ = E_UNEXPECTED;
        suspended_ = true;
        reconnectRequired_ = true;
        std::lock_guard<std::mutex> guard(queueMutex_);
        inFlight_ = false;
        queueChanged_.notify_all();
    }
    streamingFilter = nullptr;
    if (SUCCEEDED(com))
        CoUninitialize();
}
} // namespace zp
