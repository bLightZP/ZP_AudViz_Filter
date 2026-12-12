#include <streams.h>
#include <wrl/client.h>
#include <evr.h>
#include <vfw.h>
#include <dwmapi.h>
#include <dvdmedia.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mfidl.h>
#include <psapi.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <future>
#include <memory>
#include <mutex>
#include <limits>
#include <utility>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "ZPAudViz.h"
#include "ZPAudVizEffects.h"
#include "ZPAudVizSettings.h"
#include "filter/TestControl.h"
#include "filter/PropertyPage.h"
#include "filter/PropertyPageIds.h"
#include "render/Timeline.h"
#include "render/OutputSize.h"
#include "render/AdaptiveResolution.h"
#include "transport/SampleCopy.h"
#include "transport/AllocatorBudget.h"
#include "SeekingFixture.h"
using Microsoft::WRL::ComPtr;
HINSTANCE g_hInst = nullptr;
std::vector<unsigned> CaptureFixtureWindow(HWND window, unsigned width, unsigned height);
namespace {
void Check(bool condition, const char* label) {
    if (!condition)
        throw std::runtime_error(label);
}
void Hr(HRESULT result, const char* label) {
    if (FAILED(result)) {
        char message[300];
        sprintf_s(message, "%s: HRESULT 0x%08lX", label, result);
        throw std::runtime_error(message);
    }
}
struct Loaded {
    HMODULE module = nullptr;
    using CanUnload = HRESULT(WINAPI*)();
    CanUnload canUnload = nullptr;
    ComPtr<IClassFactory> factory;
    explicit Loaded(const wchar_t* path) {
        module =
            LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) {
            char message[160];
            sprintf_s(message, "LoadLibrary failed (%lu); verify DLL bitness and dependencies",
                      GetLastError());
            throw std::runtime_error(message);
        }
        using GetClass = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
        auto getClass = reinterpret_cast<GetClass>(GetProcAddress(module, "DllGetClassObject"));
        canUnload = reinterpret_cast<CanUnload>(GetProcAddress(module, "DllCanUnloadNow"));
        Check(getClass && canUnload, "required undecorated exports");
        Hr(getClass(CLSID_ZPAudViz, IID_PPV_ARGS(&factory)), "class factory");
        Check(canUnload() == S_FALSE, "factory pins DLL");
    }
    ComPtr<IBaseFilter> Create() {
        ComPtr<IBaseFilter> result;
        Hr(factory->CreateInstance(nullptr, IID_PPV_ARGS(&result)), "create filter");
        return result;
    }
    void Close() {
        factory.Reset();
        if (!module)
            return;
        const auto deadline = GetTickCount64() + 4000;
        while (canUnload && canUnload() != S_OK && GetTickCount64() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        Check(canUnload && canUnload() == S_OK, "all filter objects released before module unload");
        Check(FreeLibrary(module) != FALSE, "module unload");
        module = nullptr;
        canUnload = nullptr;
    }
    ~Loaded() {
        factory.Reset();
        if (module) {
            const auto deadline = GetTickCount64() + 4000;
            while (canUnload && canUnload() != S_OK && GetTickCount64() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (canUnload && canUnload() != S_OK) {
                std::cerr << "ERROR: DLL still has live objects\n";
                // Keep the module loaded if a test exposed outstanding cleanup; no CRT dialog.
                return;
            }
            FreeLibrary(module);
        }
    }
};
CMediaType AudioType(bool opaque = false) {
    CMediaType type;
    type.SetType(&MEDIATYPE_Audio);
    type.SetSubtype(opaque ? &MEDIASUBTYPE_DOLBY_AC3 : &MEDIASUBTYPE_PCM);
    type.SetFormatType(&FORMAT_WaveFormatEx);
    type.SetSampleSize(4);
    WAVEFORMATEX wave{};
    wave.wFormatTag = opaque ? 0x2000 : WAVE_FORMAT_PCM;
    wave.nChannels = 2;
    wave.nSamplesPerSec = 48000;
    wave.nBlockAlign = 4;
    wave.nAvgBytesPerSec = 192000;
    wave.wBitsPerSample = 16;
    Check(type.SetFormat(reinterpret_cast<BYTE*>(&wave), sizeof(wave)) != FALSE, "audio format allocation");
    return type;
}
class Source;
class SourcePin final : public CBaseOutputPin, public SeekingFixture {
    CMediaType type_;
    bool own_;
    bool seekable_;

  public:
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID iid, void** value) override {
        if (!value)
            return E_POINTER;
        if (iid == IID_IMediaSeeking && seekable_)
            return GetInterface(static_cast<IMediaSeeking*>(this), value);
        return CBaseOutputPin::NonDelegatingQueryInterface(iid, value);
    }
    std::atomic<int> qualityNotifications{0};
    STDMETHODIMP Notify(IBaseFilter*, Quality) override {
        ++qualityNotifications;
        return S_OK;
    }
    HRESULT Active() override {
        if (own_ && m_pAllocator) {
            ALLOCATOR_PROPERTIES desired{}, actual{};
            auto hr = m_pAllocator->GetProperties(&desired);
            if (FAILED(hr))
                return hr;
            hr = m_pAllocator->SetProperties(&desired, &actual);
            if (FAILED(hr))
                return hr;
        }
        return CBaseOutputPin::Active();
    }
    SourcePin(CBaseFilter* owner, CCritSec* lock, HRESULT* hr, bool opaque, bool own, bool seekable)
        : CBaseOutputPin(NAME("fixture output"), owner, lock, hr, L"out"), type_(AudioType(opaque)),
          own_(own), seekable_(seekable) {}
    HRESULT CheckMediaType(const CMediaType* type) override {
        return *type == type_ ? S_OK : VFW_E_TYPE_NOT_ACCEPTED;
    }
    HRESULT GetMediaType(int i, CMediaType* type) override {
        if (i < 0)
            return E_INVALIDARG;
        if (i)
            return VFW_S_NO_MORE_ITEMS;
        *type = type_;
        return S_OK;
    }
    HRESULT DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* properties) override {
        properties->cbBuffer = std::max(properties->cbBuffer, 4096L);
        properties->cBuffers = std::max(properties->cBuffers, 4L);
        properties->cbAlign = std::max(properties->cbAlign, 1L);
        ALLOCATOR_PROPERTIES actual{};
        auto hr = allocator->SetProperties(properties, &actual);
        if (FAILED(hr))
            return hr;
        return actual.cbBuffer >= properties->cbBuffer ? S_OK : E_FAIL;
    }
    HRESULT DecideAllocator(IMemInputPin* pin, IMemAllocator** allocator) override {
        if (!own_)
            return CBaseOutputPin::DecideAllocator(pin, allocator);
        ALLOCATOR_PROPERTIES props{4, 4096, 1, 0};
        auto hr = InitAllocator(allocator);
        if (FAILED(hr))
            return hr;
        hr = DecideBufferSize(*allocator, &props);
        if (SUCCEEDED(hr))
            hr = pin->NotifyAllocator(*allocator, FALSE);
        if (FAILED(hr)) {
            (*allocator)->Release();
            *allocator = nullptr;
        }
        return hr;
    }
};
class Source final : public CBaseFilter {
    CCritSec lock_;

  public:
    SourcePin pin;
    Source(bool opaque = false, bool own = false, bool seekable = false)
        : CBaseFilter(NAME("deterministic source"), nullptr, &lock_, GUID_NULL),
          pin(this, &lock_, &scratch_, opaque, own, seekable) {}
    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int i) override { return i == 0 ? &pin : nullptr; }

  private:
    HRESULT scratch_ = S_OK;
};
struct Observation {
    std::vector<BYTE> bytes;
    AM_SAMPLE2_PROPERTIES properties{};
    LONGLONG mediaStart = 0, mediaStop = 0;
    HRESULT mediaResult = E_FAIL;
    bool dynamicType = false;
    CMediaType dynamicValue;
};
Observation Observe(IMediaSample* sample) {
    Observation result;
    BYTE* data = nullptr;
    Hr(sample->GetPointer(&data), "sample pointer");
    result.bytes.assign(data, data + sample->GetActualDataLength());
    ComPtr<IMediaSample2> sample2;
    Hr(sample->QueryInterface(IID_PPV_ARGS(&sample2)), "sample2");
    Hr(sample2->GetProperties(sizeof(result.properties), reinterpret_cast<BYTE*>(&result.properties)),
       "sample properties");
    result.dynamicType = (result.properties.dwSampleFlags & AM_SAMPLE_TYPECHANGED) != 0;
    if (result.dynamicType && result.properties.pMediaType)
        result.dynamicValue = *result.properties.pMediaType;
    // Pointers belong to the live sample and are compared separately, never retained.
    result.properties.pbBuffer = nullptr;
    result.properties.pMediaType = nullptr;
    result.properties.cbBuffer = 0;
    result.mediaResult = sample->GetMediaTime(&result.mediaStart, &result.mediaStop);
    return result;
}
class SinkPin final : public CBaseInputPin {
    bool video_;
    bool constrained_;

  public:
    std::atomic<int> count{0}, eosCount{0};
    std::atomic<bool> block{false}, fail{false}, entered{false}, flushing{false};
    bool collect = true;
    std::atomic<bool> fixedVideoSize{false}, rejectAttachedResize{false};
    std::atomic<bool> ribbonImage{true};
    std::atomic<bool> requireOpArt{false};
    std::atomic<unsigned> nonOpArtFrames{0};
    std::function<void(REFERENCE_TIME, const BYTE*, size_t)> onVideo;
    std::function<void()> onReceive;
    std::function<void(IMediaSample*)> onAudio;
    std::function<void()> onSegment;
    std::atomic<int> flushDelayMs{0};
    std::vector<Observation> observations;
    ALLOCATOR_PROPERTIES videoRequirements{};
    std::atomic<int> eosAtCount{-1}, segmentCount{0};
    std::atomic<double> segmentRate{0};
    std::atomic<LONGLONG> segmentStart{0}, segmentStop{0};
    std::atomic<LONGLONG> lastVideoStart{-1}, lastVideoStop{-1};
    SinkPin(CBaseFilter* owner, CCritSec* lock, HRESULT* hr, bool video, bool constrained)
        : CBaseInputPin(NAME("fixture input"), owner, lock, hr, L"in"), video_(video),
          constrained_(constrained) {}
    STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES* properties) override {
        if (!properties)
            return E_POINTER;
        if (video_ && videoRequirements.cBuffers) {
            *properties = videoRequirements;
            return S_OK;
        }
        if (!constrained_)
            return E_NOTIMPL;
        *properties = {4, 4096, 16, 32};
        return S_OK;
    }
    STDMETHODIMP NotifyAllocator(IMemAllocator* allocator, BOOL readOnly) override {
        if (constrained_) {
            ALLOCATOR_PROPERTIES properties{};
            auto hr = allocator->GetProperties(&properties);
            if (FAILED(hr))
                return hr;
            if (properties.cbBuffer < 4096 || properties.cBuffers < 4 || properties.cbAlign < 16 ||
                properties.cbAlign % 16 || properties.cbPrefix < 32)
                return VFW_E_BADALIGN;
        }
        return CBaseInputPin::NotifyAllocator(allocator, readOnly);
    }
    HRESULT CheckMediaType(const CMediaType* type) override {
        if (video_ && fixedVideoSize && IsConnected() && type->formattype == FORMAT_VideoInfo2 &&
            m_mt.formattype == FORMAT_VideoInfo2 &&
            reinterpret_cast<const VIDEOINFOHEADER2*>(type->pbFormat)->rcSource.bottom !=
                reinterpret_cast<const VIDEOINFOHEADER2*>(m_mt.pbFormat)->rcSource.bottom)
            return VFW_E_TYPE_NOT_ACCEPTED;
        return type->majortype == (video_ ? MEDIATYPE_Video : MEDIATYPE_Audio) ? S_OK
                                                                               : VFW_E_TYPE_NOT_ACCEPTED;
    }
    STDMETHODIMP Receive(IMediaSample* sample) override {
        entered = true;
        if (onReceive) {
            auto callback = std::move(onReceive);
            callback();
        }
        while (block && !flushing)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (flushing)
            return S_FALSE;
        if (fail)
            return E_FAIL;
        if (!video_ && collect) {
            if (onAudio) onAudio(sample);
            observations.push_back(Observe(sample));
        }
        else if (video_) {
            AM_MEDIA_TYPE* attached = nullptr;
            Hr(sample->GetMediaType(&attached), "sample layout");
            std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> owner(attached, &DeleteMediaType);
            if (attached) {
                CMediaType type(*attached);
                if (rejectAttachedResize && type.formattype == FORMAT_VideoInfo2 && m_mt.formattype == FORMAT_VideoInfo2 &&
                    reinterpret_cast<const VIDEOINFOHEADER2*>(type.pbFormat)->rcSource.bottom !=
                        reinterpret_cast<const VIDEOINFOHEADER2*>(m_mt.pbFormat)->rcSource.bottom)
                    return VFW_E_TYPE_NOT_ACCEPTED;
                Hr(SetMediaType(&type), "apply sample layout");
            }
            REFERENCE_TIME start = 0, stop = 0;
            Hr(sample->GetTime(&start, &stop), "video sample time");
            lastVideoStart = start;
            lastVideoStop = stop;
            BYTE* pixels = nullptr;
            Hr(sample->GetPointer(&pixels), "video pointer");
            if (onVideo) onVideo(start, pixels, sample->GetActualDataLength());
            const auto* bitmap = m_mt.formattype == FORMAT_VideoInfo2
                                     ? &reinterpret_cast<const VIDEOINFOHEADER2*>(m_mt.pbFormat)->bmiHeader
                                     : &reinterpret_cast<const VIDEOINFOHEADER*>(m_mt.pbFormat)->bmiHeader;
            const auto stride = bitmap->biWidth * 4;
            Check(sample->GetActualDataLength() == stride * std::abs(bitmap->biHeight), "payload matches advertised raster");
            const auto red = bitmap->biHeight > 0 ? (bitmap->biHeight - 1) * stride : 0;
            const RECT source = m_mt.formattype == FORMAT_VideoInfo2
                                    ? reinterpret_cast<const VIDEOINFOHEADER2*>(m_mt.pbFormat)->rcSource
                                    : reinterpret_cast<const VIDEOINFOHEADER*>(m_mt.pbFormat)->rcSource;
            const auto logicalWidth = IsRectEmpty(&source) ? bitmap->biWidth : source.right;
            const auto lastColumn = (logicalWidth - 1) * 4;
            const auto blue =
                bitmap->biHeight > 0 ? lastColumn : sample->GetActualDataLength() - stride + lastColumn;
            for (LONG y = 0; y < std::abs(bitmap->biHeight); ++y)
                for (LONG x = logicalWidth * 4; x < stride; ++x)
                    Check(pixels[y * stride + x] == 0, "stride padding cleared");
            // The scene's unlit corner gradient has a known top-to-bottom direction.
            // This checks orientation/channel layout without drawing debug markers.
            if (ribbonImage) {
                Check(pixels[red] > pixels[red + 2] && pixels[blue] > pixels[blue + 2], "scene BGR layout");
                Check(pixels[blue] > pixels[red] + 2, "scene gradient orientation");
            }
            if (requireOpArt) {
                // The optical print has broad, nearly neutral ivory stripes.
                // Inspect both sides to reject a colored bootstrap ribbon.
                unsigned light = 0;
                for (LONG y = 0; y < std::abs(bitmap->biHeight); ++y) {
                    for (LONG x : {1L, logicalWidth - 2}) {
                        const BYTE* rgb = pixels + y * stride + x * 4;
                        const auto darkest = std::min({rgb[0],rgb[1],rgb[2]});
                        const auto brightest = std::max({rgb[0],rgb[1],rgb[2]});
                        if (darkest > 82 && brightest-darkest < 24) ++light;
                    }
                }
                if (light < unsigned(std::abs(bitmap->biHeight))/6) ++nonOpArtFrames;
            }
            for (LONG y = 0; y < std::abs(bitmap->biHeight); ++y)
                for (LONG x = 0; x < logicalWidth; ++x)
                    Check(pixels[y * stride + x * 4 + 3] == 255, "opaque native output");
        }
        ++count;
        return S_OK;
    }
    STDMETHODIMP BeginFlush() override {
        const auto delay = flushDelayMs.load();
        if (delay)
            std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        flushing = true;
        return CBaseInputPin::BeginFlush();
    }
    STDMETHODIMP EndFlush() override {
        flushing = false;
        return CBaseInputPin::EndFlush();
    }
    STDMETHODIMP EndOfStream() override {
        eosAtCount = count.load();
        ++eosCount;
        return S_OK;
    }
    STDMETHODIMP NewSegment(REFERENCE_TIME start, REFERENCE_TIME stop, double rate) override {
        if (onSegment) {
            auto callback = std::move(onSegment);
            callback();
        }
        segmentStart = start;
        segmentStop = stop;
        segmentRate = rate;
        ++segmentCount;
        return S_OK;
    }
};
class Sink final : public CBaseFilter {
    CCritSec lock_;

  public:
    SinkPin pin;
    explicit Sink(bool video, bool constrained = false)
        : CBaseFilter(NAME("fixture sink"), nullptr, &lock_, GUID_NULL),
          pin(this, &lock_, &scratch_, video, constrained) {}
    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int i) override { return i == 0 ? &pin : nullptr; }

  private:
    HRESULT scratch_ = S_OK;
};
ComPtr<IPin> Pin(IBaseFilter* filter, const wchar_t* id) {
    ComPtr<IPin> result;
    Hr(filter->FindPin(id, &result), "FindPin");
    return result;
}
void Wait(const std::function<bool()>& predicate, int milliseconds, const char* label) {
    const auto deadline = GetTickCount64() + milliseconds;
    while (!predicate() && GetTickCount64() < deadline) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(predicate(), label);
}
ZPAudVizStatus Status(IZPAudVizControl* control) {
    ZPAudVizStatus status{};
    status.size = sizeof(status);
    status.version = ZP_ABI_VERSION;
    Hr(control->GetStatus(&status), "status");
    return status;
}
struct Graph {
    ComPtr<IGraphBuilder> graph;
    ComPtr<IMediaControl> media;
    ComPtr<IBaseFilter> filter, sourceRef, audioRef, videoRef;
    Source* source = nullptr;
    Sink* audio = nullptr;
    Sink* video = nullptr;
    ComPtr<IZPAudVizControl> control;
    ComPtr<IPin> inputPin, audioPin, videoPin;
    Graph(Loaded& loaded, bool videoConnected = true, bool outputFirst = false, bool own = false,
          bool opaque = false, int width = 320, int height = 180, bool constrained = false,
          std::uint32_t resolutionLimit = ZP_RESOLUTION_1440P, bool seekable = false) {
        Hr(CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&graph)), "graph");
        Hr(graph.As(&media), "graph control");
        filter = loaded.Create();
        Hr(filter.As(&control), "control QI");
        auto config = ZPAudVizDefaultConfiguration();
        config.width = width;
        config.height = height;
        config.resolutionLimit = resolutionLimit;
        Hr(control->SetConfiguration(&config), "configure");
        source = new Source(opaque, own, seekable);
        sourceRef = source;
        audio = new Sink(false, constrained);
        audioRef = audio;
        Hr(graph->AddFilter(sourceRef.Get(), L"source"), "add source");
        Hr(graph->AddFilter(filter.Get(), L"visualization"), "add visualization");
        Hr(graph->AddFilter(audioRef.Get(), L"audio collector"), "add audio collector");
        inputPin = Pin(filter.Get(), L"input");
        audioPin = Pin(filter.Get(), L"audio");
        videoPin = Pin(filter.Get(), L"video");
        auto type = AudioType(opaque);
        if (outputFirst)
            Hr(graph->ConnectDirect(audioPin.Get(), &audio->pin, &type), "audio first");
        Hr(graph->ConnectDirect(&source->pin, inputPin.Get(), &type), "source input");
        if (!outputFirst)
            Hr(graph->ConnectDirect(audioPin.Get(), &audio->pin, &type), "audio output");
        if (videoConnected) {
            video = new Sink(true);
            videoRef = video;
            Hr(graph->AddFilter(videoRef.Get(), L"video collector"), "add video collector");
            Hr(graph->ConnectDirect(videoPin.Get(), &video->pin, nullptr), "video output");
        }
    }
    ~Graph() {
        // Some boundary cases activate individual filters while the graph
        // manager remains stopped. Always settle every activated component.
        if (filter)
            filter->Stop();
        if (sourceRef)
            sourceRef->Stop();
        if (audioRef)
            audioRef->Stop();
        if (videoRef)
            videoRef->Stop();
        if (media)
            media->Stop();
    }
    Observation Send(int index, bool attachType = false, bool noTime = false, bool capture = true,
                     unsigned dynamicRate = 48000) {
        ComPtr<IMediaSample> sample;
        Hr(source->pin.GetDeliveryBuffer(&sample, nullptr, nullptr, 0), "fixture buffer");
        BYTE* bytes = nullptr;
        Hr(sample->GetPointer(&bytes), "fixture pointer");
        const int length = 1000 + (index % 17);
        for (int i = 0; i < length; ++i)
            bytes[i] = static_cast<BYTE>((i * 13 + index * 7) & 255);
        Hr(sample->SetActualDataLength(length), "fixture length");
        REFERENCE_TIME start = index * 100000ll, stop = start + 100000;
        Hr(sample->SetTime(noTime ? nullptr : &start, noTime ? nullptr : &stop), "fixture time");
        LONGLONG mediaStart = index * 480ll, mediaStop = mediaStart + 480;
        Hr(sample->SetMediaTime(noTime ? nullptr : &mediaStart, noTime ? nullptr : &mediaStop),
           "fixture media time");
        Hr(sample->SetSyncPoint((index % 2) == 0), "sync flag");
        Hr(sample->SetDiscontinuity((index % 3) == 0), "discontinuity flag");
        Hr(sample->SetPreroll((index % 5) == 0), "preroll flag");
        if (attachType) {
            auto type = AudioType();
            auto* wave = reinterpret_cast<WAVEFORMATEX*>(type.pbFormat);
            wave->nSamplesPerSec = dynamicRate;
            wave->nAvgBytesPerSec = dynamicRate * wave->nBlockAlign;
            Check(inputPin->QueryAccept(&type) == S_OK, "dynamic audio QueryAccept");
            Hr(sample->SetMediaType(&type), "fixture dynamic type");
        } else
            Hr(sample->SetMediaType(nullptr), "clear fixture dynamic type");
        ComPtr<IMediaSample2> sample2;
        Hr(sample.As(&sample2), "fixture sample2");
        AM_SAMPLE2_PROPERTIES props{};
        Hr(sample2->GetProperties(sizeof(props), reinterpret_cast<BYTE*>(&props)), "get fixture props");
        props.dwTypeSpecificFlags = 0x41;
        props.dwStreamId = AM_STREAM_MEDIA;
        Hr(sample2->SetProperties(sizeof(props), reinterpret_cast<BYTE*>(&props)), "fixture specific flags");
        Observation observation;
        if (capture)
            observation = Observe(sample.Get());
        Hr(source->pin.Deliver(sample.Get()), "audio deliver");
        return observation;
    }
    Observation SendTone(int index, unsigned rate = 48000, bool attach = false,
                         bool tone = true, unsigned skipFrames = 0) {
        ComPtr<IMediaSample> sample;
        Hr(source->pin.GetDeliveryBuffer(&sample, nullptr, nullptr, 0), "tone buffer");
        const auto frames = rate / 100;
        Check(frames * 4 <= static_cast<unsigned>(sample->GetSize()), "tone fits source pool");
        BYTE* bytes = nullptr;
        Hr(sample->GetPointer(&bytes), "tone pointer");
        for (unsigned frame = 0; frame < frames; ++frame) {
            const auto value = static_cast<std::int16_t>(
                (tone && frame >= skipFrames ? 16384 : 0) *
                std::sin(6.283185307179586 * 1000 * (static_cast<double>(index) * frames + frame) / rate));
            std::memcpy(bytes + frame * 4, &value, 2);
            std::memcpy(bytes + frame * 4 + 2, &value, 2);
        }
        Hr(sample->SetActualDataLength(frames * 4), "tone length");
        REFERENCE_TIME begin = index * 100000ll, end = begin + 100000;
        Hr(sample->SetTime(&begin, &end), "tone presentation time");
        if (attach) {
            auto type = AudioType();
            auto* wave = reinterpret_cast<WAVEFORMATEX*>(type.pbFormat);
            wave->nSamplesPerSec = rate;
            wave->nAvgBytesPerSec = rate * 4;
            Hr(sample->SetMediaType(&type), "tone format transition");
        } else
            Hr(sample->SetMediaType(nullptr), "tone clears format attachment");
        auto expected = Observe(sample.Get());
        Hr(source->pin.Deliver(sample.Get()), "tone delivery");
        return expected;
    }
};
void Compare(const Observation& a, const Observation& b) {
    Check(a.bytes == b.bytes, "audio bytes");
    const auto& x = a.properties;
    const auto& y = b.properties;
    Check(x.cbData == y.cbData && x.dwTypeSpecificFlags == y.dwTypeSpecificFlags &&
              x.dwSampleFlags == y.dwSampleFlags && x.lActual == y.lActual && x.tStart == y.tStart &&
              x.tStop == y.tStop && x.dwStreamId == y.dwStreamId,
          "audio sample2 properties");
    Check(a.dynamicType == b.dynamicType, "dynamic media type flag");
    Check(a.mediaResult == b.mediaResult && a.mediaStart == b.mediaStart && a.mediaStop == b.mediaStop,
          "media times");
    if (a.dynamicType) {
        Check(a.dynamicValue == b.dynamicValue, "dynamic media type contents");
        Check(a.dynamicValue.bFixedSizeSamples == b.dynamicValue.bFixedSizeSamples &&
                  a.dynamicValue.bTemporalCompression == b.dynamicValue.bTemporalCompression &&
                  a.dynamicValue.lSampleSize == b.dynamicValue.lSampleSize &&
                  a.dynamicValue.pUnk == b.dynamicValue.pUnk,
              "dynamic media type sample semantics");
    }
}
void QualityInterfaceTest(Loaded& loaded) {
    Check(IID_IQualityControl == __uuidof(IQualityControl), "DirectShow GUID provider in native client");
    auto filter = loaded.Create();
    for (const auto* id : {L"input", L"audio", L"video"}) {
        auto pin = Pin(filter.Get(), id);
        ComPtr<IQualityControl> quality;
        const auto hr =
            pin->QueryInterface(IID_IQualityControl, reinterpret_cast<void**>(quality.GetAddressOf()));
        Hr(hr, "fresh pin quality interface");
        ComPtr<IQualityControl> typedQuality;
        Hr(pin.As(&typedQuality), "standard typed pin quality interface");
        ComPtr<IUnknown> pinIdentity, qualityIdentity;
        Hr(pin.As(&pinIdentity), "pin identity");
        Hr(quality.As(&qualityIdentity), "quality identity");
        Check(pinIdentity == qualityIdentity, "pin quality shares COM identity");
        ComPtr<IPin> roundTrip;
        Hr(typedQuality.As(&roundTrip), "quality back to pin");
        Check(roundTrip == pin, "quality round trip returns original pin");
    }
}
void FactoryTest(Loaded& loaded) {
    {
        auto filter = loaded.Create();
        ComPtr<IZPAudVizControl> control;
        Hr(filter.As(&control), "resolution control");
        auto config = ZPAudVizDefaultConfiguration();
        config.width = 3840;
        config.height = 2160;
        Hr(control->SetConfiguration(&config), "default 1440p cap");
        auto status = Status(control.Get());
        Check(status.width == 2560 && status.height == 1440 && (status.flags & ZP_STATUS_RESOLUTION_CAPPED),
              "4K monitor defaults to 1440p");
        config.resolutionLimit = ZP_RESOLUTION_4K;
        Hr(control->SetConfiguration(&config), "4K opt-in");
        status = Status(control.Get());
        Check(status.width == 3840 && status.height == 2160 && !(status.flags & ZP_STATUS_RESOLUTION_CAPPED),
              "4K opt-in effective size");
        config.resolutionLimit = 0;
        config.width = 2160;
        config.height = 3840;
        Hr(control->SetConfiguration(&config), "portrait cap");
        status = Status(control.Get());
        Check(status.width == 1440 && status.height == 2560, "portrait aspect and orientation");
        config.resolutionLimit = 1234;
        Check(control->SetConfiguration(&config) == E_INVALIDARG, "invalid resolution limit");
        const auto native = zp::FitOutput(1920, 1080, 1440);
        Check(native.width == 1920 && native.height == 1080, "no resolution upscaling");
        const auto ultrawide = zp::FitOutput(3440, 1440, 1440);
        Check(ultrawide.width == 2560 && ultrawide.height == 1071, "ultrawide aspect cap");
        const auto extreme = zp::FitOutput(1, 16384, 1440);
        Check(extreme.width == 1 && extreme.height == 2560, "extreme dimensions stay nonzero");
    }
    for (int i = 0; i < 50; ++i) {
        auto filter = loaded.Create();
        ComPtr<IZPAudVizControl> control;
        Hr(filter.As(&control), "control");
        ZPAudVizCapabilities caps{sizeof(caps), ZP_ABI_VERSION};
        Hr(control->GetCapabilities(&caps), "capabilities");
        auto config = ZPAudVizDefaultConfiguration();
        config.width = UINT32_MAX;
        Check(control->SetConfiguration(&config) == E_INVALIDARG, "overflow rejection");
        config = ZPAudVizDefaultConfiguration();
        config.fpsNumerator = 60000;
        config.fpsDenominator = 1001;
        Hr(control->SetConfiguration(&config), "rational FPS");
        auto status = Status(control.Get());
        Check(status.fpsNumerator == 60000 && status.fpsDenominator == 1001, "ABI status");
        ComPtr<IEnumPins> pins;
        Hr(filter->EnumPins(&pins), "enum pins");
        const wchar_t* names[] = {L"input", L"audio", L"video"};
        for (int p = 0; p < 3; ++p) {
            ComPtr<IPin> pin;
            Check(pins->Next(1, &pin, nullptr) == S_OK, "pin count");
            LPWSTR id = nullptr;
            Hr(pin->QueryId(&id), "pin id");
            Check(wcscmp(id, names[p]) == 0, "stable pin IDs");
            CoTaskMemFree(id);
        }
    }
    Check(zp::FrameTime(60000, 60000, 1001) == 10010000000ll, "rational timeline");
    Check(zp::FrameTime(60ull * 60 * 60 * 24 * 365, 60, 1) == 315360000000000ll, "one year timeline");
    bool overflow = false;
    try {
        zp::FrameTime(UINT64_MAX, 1, 1000000);
    } catch (const std::overflow_error&) {
        overflow = true;
    }
    Check(overflow, "timeline overflow");
}
void GraphTest(Loaded& loaded) {
    for (bool first : {false, true})
        for (bool own : {false, true}) {
            Graph g(loaded, false, first, own);
            CMediaType altered;
            Hr(g.inputPin->ConnectionMediaType(&altered), "original audio semantics");
            altered.bTemporalCompression = !altered.bTemporalCompression;
            Check(g.inputPin->QueryAccept(&altered) == S_FALSE &&
                      g.audioPin->QueryAccept(&altered) == S_FALSE,
                  "initial connection preserves audio type flags");
            Hr(g.media->Run(), "dynamic audio Run");
            auto expected = g.Send(0, true, false, true, 96000);
            Compare(expected, g.audio->pin.observations.back());
            CMediaType inputType, outputType;
            Hr(g.inputPin->ConnectionMediaType(&inputType), "dynamic input type");
            Hr(g.audioPin->ConnectionMediaType(&outputType), "dynamic output type");
            Check(inputType == expected.dynamicValue && outputType == expected.dynamicValue,
                  "dynamic types stay unchanged on both pins");
        }
    for (bool constrained : {false, true})
        for (bool first : {false, true})
            for (bool own : {false, true})
                for (bool opaque : {false, true}) {
                    Graph g(loaded, false, first, own, opaque, 320, 180, constrained);
                    Hr(g.media->Run(), "audio-only Run");
                    for (int i = 0; i < 20; ++i) {
                        auto expected = g.Send(i, !opaque && i == 7, i == 9);
                        Compare(expected, g.audio->pin.observations.back());
                    }
                    Check(Status(g.control.Get()).generated == 0, "audio-only no GPU");
                    Hr(g.source->pin.DeliverBeginFlush(), "audio flush");
                    Hr(g.source->pin.DeliverEndFlush(), "audio end flush");
                    Hr(g.source->pin.DeliverNewSegment(0, 10000000, 1), "new segment");
                    auto expected = g.Send(25);
                    Compare(expected, g.audio->pin.observations.back());
                    Hr(g.source->pin.DeliverEndOfStream(), "audio EOS");
                    Check(g.audio->pin.eosCount == 1, "audio EOS exactly once");
                    Hr(g.media->Stop(), "audio Stop");
                    Hr(g.media->Run(), "audio restart");
                    g.Send(26);
                }
    for (int mode = 0; mode < 4; ++mode) {
        Graph g(loaded, mode != 3);
        ComPtr<IQualityControl> audioQuality, videoQuality;
        Hr(g.audioPin->QueryInterface(IID_IQualityControl,
                                      reinterpret_cast<void**>(audioQuality.GetAddressOf())),
           "audio quality control");
        Hr(g.videoPin->QueryInterface(IID_IQualityControl,
                                      reinterpret_cast<void**>(videoQuality.GetAddressOf())),
           "video quality control");
        Quality late{Famine, 500, 5000000, 10000000};
        Hr(videoQuality->Notify(g.filter.Get(), late), "late video notification");
        Check(g.source->pin.qualityNotifications == 0, "video lateness stays off audio route");
        Hr(audioQuality->Notify(g.filter.Get(), late), "audio quality notification");
        Check(g.source->pin.qualityNotifications == 1, "audio quality route preserved");
        if (g.video) {
            g.video->pin.block = (mode == 0);
            g.video->pin.fail = (mode == 1);
        }
        Hr(g.media->Run(), "graph Run");
        if (g.video)
            Wait(
                [&] {
                    return g.video->pin.entered.load() || FAILED(Status(g.control.Get()).lastVideoResult);
                },
                4000, "video worker startup");
        if (g.video)
            Check(!FAILED(Status(g.control.Get()).lastVideoResult) || mode == 1,
                  "hardware device and transport");
        const auto start = GetTickCount64();
        for (int i = 0; i < 100; ++i)
            g.Send(i);
        Check(GetTickCount64() - start < 1000, "audio independent of video");
        Check(g.audio->pin.count == 100, "audio count under video stress");
        if (g.video) {
            Hr(g.source->pin.DeliverBeginFlush(), "blocked video flush");
            Hr(g.source->pin.DeliverEndFlush(), "video end flush");
            g.video->pin.block = false;
            g.Send(100);
            Hr(g.source->pin.DeliverEndOfStream(), "video EOS");
            Wait([&] { return g.video->pin.eosCount == 1; }, 4000, "video completion");
        }
        const auto before = GetTickCount64();
        Hr(g.media->Stop(), "graph Stop");
        Check(GetTickCount64() - before < 2000, "bounded Stop");
    }
    // First-sample EOS: no synthetic tail and no audio wait.
    {
        Graph g(loaded);
        Hr(g.media->Pause(), "zero-length Pause");
        Hr(g.source->pin.DeliverEndOfStream(), "zero-length EOS");
        Wait([&] { return g.video->pin.eosCount == 1; }, 4000, "paused-at-EOS completion");
    }
}
class FixtureClock final : public IReferenceClock {
    std::atomic<ULONG> refs_{1};
    ULONGLONG origin_ = GetTickCount64();

  public:
    std::atomic<bool> fail{false};
    std::atomic<LONGLONG> fixed{INT64_MIN};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** value) override {
        if (!value)
            return E_POINTER;
        *value = nullptr;
        if (iid != IID_IUnknown && iid != IID_IReferenceClock)
            return E_NOINTERFACE;
        *value = static_cast<IReferenceClock*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto refs = --refs_;
        if (!refs)
            delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE GetTime(REFERENCE_TIME* value) override {
        if (!value)
            return E_POINTER;
        if (fail)
            return E_FAIL;
        *value = fixed != INT64_MIN ? fixed.load() : 900000000000ll + (GetTickCount64() - origin_) * 10000;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE AdviseTime(REFERENCE_TIME, REFERENCE_TIME, HEVENT, DWORD_PTR*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE AdvisePeriodic(REFERENCE_TIME, REFERENCE_TIME, HSEMAPHORE,
                                             DWORD_PTR*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Unadvise(DWORD_PTR) override { return S_OK; }
};
void AnalysisGraphTest(Loaded& loaded) {
    {
        Graph g(loaded, true, false, true);
        ComPtr<IZPAudVizTestControl> testing;
        Hr(g.filter.As(&testing), "analysis probe interface");
        Hr(testing->InjectFault(1), "headless CPU correctness path");
        Hr(g.media->Run(), "analysis graph Run");
        unsigned realWindows[2]{};
        auto knownDrops = Status(g.control.Get()).analysisDrops;
        int primingUntil = 7;
        for (int i = 0; i < 120; ++i) {
            const auto expected = g.SendTone(i, i < 60 ? 48000 : 96000, i == 60);
            Compare(expected, g.audio->pin.observations.back());
            // Yield to the real worker; this is not wall-clock playback pacing.
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (i >= primingUntil && (i < 60 || i >= 67) && i % 4 == 3) {
                const auto time = (i + 1) * 100000ll - 1;
                bool fresh = false;
                Wait(
                    [&] {
                        std::uint32_t mode = 0;
                        std::int64_t analyzed = 0;
                        float rms = 0;
                        const auto hr = testing->ProbeAnalysis(time, &mode, &analyzed, &rms);
                        Check(hr == S_OK && analyzed <= time, "analysis never selects future features");
                        fresh = mode == ZP_ANALYSIS_REAL && analyzed >= time - 150000;
                        if (fresh) {
                            Check(std::isfinite(rms) && rms > 0.10f && rms < 0.37f,
                                  "bounded real/synthetic RMS at each sample rate");
                            // A format transition or a permitted capture gap
                            // crossfades for 400 ms before exposing full RMS.
                            if (!Status(g.control.Get()).analysisDrops && (i >= 43 && i < 60 || i >= 103))
                                Check(rms > 0.34f, "settled real feature RMS");
                        }
                        return fresh || Status(g.control.Get()).analysisDrops != knownDrops;
                    },
                    4000, "analysis worker keeps causal feature history");
                const auto drops = Status(g.control.Get()).analysisDrops;
                if (fresh) {
                    ++realWindows[i < 60 ? 0 : 1];
                }
                if (drops != knownDrops) {
                    // Best-effort capture may skip on lock contention. A gap
                    // re-primes the FFT; sending more source data is required,
                    // rather than waiting for an impossible missing window.
                    knownDrops = drops;
                    primingUntil = i + 8;
                }
            }
        }
        Check(realWindows[0] >= 3 && realWindows[1] >= 3,
              "real causal history at both rates despite permitted capture skips");
        Check(g.audio->pin.count == 120, "analysis never changes audio delivery");
        ComPtr<IMediaSample> startOnly;
        Hr(g.source->pin.GetDeliveryBuffer(&startOnly, nullptr, nullptr, 0), "start-only buffer");
        BYTE* payload = nullptr;
        Hr(startOnly->GetPointer(&payload), "start-only payload");
        std::memset(payload, 0, 16);
        Hr(startOnly->SetActualDataLength(16), "start-only length");
        Hr(startOnly->SetMediaType(nullptr), "start-only format");
        REFERENCE_TIME extremeStart = INT64_MAX;
        Hr(startOnly->SetTime(&extremeStart, nullptr), "extreme start-only time");
        const auto expectedStartOnly = Observe(startOnly.Get());
        Hr(g.source->pin.Deliver(startOnly.Get()), "extreme time audio forwarding");
        Compare(expectedStartOnly, g.audio->pin.observations.back());
        Wait(
            [&] {
                std::uint32_t sourceMode = 0;
                std::int64_t through = 0;
                float level = 0;
                return testing->ProbeAnalysis(INT64_MAX, &sourceMode, &through, &level) == S_OK &&
                       sourceMode == ZP_ANALYSIS_UNTIMED && std::isfinite(level);
            },
            4000, "overflowing derived endpoint uses untimed analysis");
    }
    for (bool opaque : {false, true}) {
        Graph g(loaded, true, false, true, opaque);
        ComPtr<IZPAudVizTestControl> testing;
        Hr(g.filter.As(&testing), "fallback probe interface");
        Hr(testing->InjectFault(1), "fallback CPU correctness path");
        Hr(g.media->Run(), "analysis fallback Run");
        for (int i = 0; i < 8; ++i) {
            const auto expected = g.Send(i, false, !opaque);
            Compare(expected, g.audio->pin.observations.back());
        }
        Wait(
            [&] {
                std::uint32_t mode = 0;
                std::int64_t analyzed = 0;
                float rms = 0;
                return testing->ProbeAnalysis(1000000, &mode, &analyzed, &rms) == S_OK &&
                       mode == (opaque ? ZP_ANALYSIS_UNSUPPORTED : ZP_ANALYSIS_UNTIMED);
            },
            4000, "unsupported and untimed reasons remain distinct");
    }
}
void ResilienceTest(Loaded& loaded, bool faults, int cycles = 40) {
    // The host stops only the peer branch for a coordinated reconnect. Audio stays live.
    {
        Graph g(loaded, true, false, true);
        Hr(g.media->Run(), "resilience Run");
        Wait([&] { return g.video->pin.count > 2; }, 4000, "initial video");
        for (int cycle = 0; cycle < cycles; ++cycle) {
            if (cycles > 100 && cycle % 100 == 0)
                std::cerr << "reconnect cycle " << cycle << "/" << cycles << "\n";
            g.video->pin.block = true;
            Hr(g.videoPin->Disconnect(), "active video detach");
            Hr(g.videoRef->Stop(), "stop peer branch");
            Hr(g.video->pin.Disconnect(), "detach video peer");
            auto expected = g.Send(cycle);
            Compare(expected, g.audio->pin.observations.back());
            auto config = ZPAudVizDefaultConfiguration();
            config.width = cycle % 2 ? 320 : 336;
            config.height = 180;
            Hr(g.control->SetConfiguration(&config), "active disconnected configuration");
            Hr(g.videoPin->Connect(&g.video->pin, nullptr), "active video reconnect");
            g.video->pin.block = false;
            Hr(g.videoRef->Run(0), "resume peer branch");
            const auto previous = g.video->pin.count.load();
            Wait([&] { return g.video->pin.count > previous; }, 4000, "video resumes");
        }
        // A slow third-party flush must not stall the audio control/streaming path.
        g.video->pin.flushDelayMs = 150;
        auto before = GetTickCount64();
        Hr(g.source->pin.DeliverBeginFlush(), "asynchronous video flush");
        Hr(g.source->pin.DeliverEndFlush(), "asynchronous video end flush");
        Check(GetTickCount64() - before < 100, "audio control independent of slow video flush");
        g.Send(50);
        g.video->pin.flushDelayMs = 0;
        // Running configuration is retained as pending until video is detached.
        auto config = ZPAudVizDefaultConfiguration();
        config.width = 352;
        config.height = 198;
        Check(g.control->SetConfiguration(&config) == ZP_S_RECONNECT_REQUIRED, "pending configuration");
        Check(Status(g.control.Get()).width != 352 &&
                  (Status(g.control.Get()).flags & ZP_STATUS_RECONNECT_REQUIRED),
              "old format remains valid");
        Hr(g.videoPin->Disconnect(), "apply pending detach");
        Check(Status(g.control.Get()).width == 352, "pending applies at reconnect boundary");
        // Audio output gap and reconnect with an independently owned upstream pool.
        Hr(g.audioPin->Disconnect(), "active audio detach");
        Hr(g.audioRef->Stop(), "stop audio peer branch");
        Hr(g.audio->pin.Disconnect(), "detach audio peer");
        const auto count = g.audio->pin.count.load();
        g.Send(51);
        Check(g.audio->pin.count == count, "gap discards without a hard error");
        auto type = AudioType();
        Hr(g.audioPin->Connect(&g.audio->pin, &type), "active audio reconnect");
        Hr(g.audioRef->Run(0), "resume audio peer");
        auto expected = g.Send(52);
        Compare(expected, g.audio->pin.observations.back());
        // Input detach/reconnect leaves the output type intact.
        Hr(g.sourceRef->Stop(), "stop source branch");
        Hr(g.source->pin.Disconnect(), "detach source peer");
        Hr(g.inputPin->Disconnect(), "active input detach");
        auto changed = AudioType();
        auto* changedWave = reinterpret_cast<WAVEFORMATEX*>(changed.pbFormat);
        changedWave->nSamplesPerSec = 96000;
        changedWave->nAvgBytesPerSec = 384000;
        Check(g.inputPin->ReceiveConnection(&g.source->pin, &changed) == VFW_E_TYPE_NOT_ACCEPTED,
              "physical input format change requires coordinated audio output reconnect");
        Hr(g.source->pin.Connect(g.inputPin.Get(), &type), "active input reconnect");
        Hr(g.sourceRef->Run(0), "resume source branch");
        expected = g.Send(53, true, true, true, 96000);
        Compare(expected, g.audio->pin.observations.back());
        Hr(g.source->pin.DeliverEndOfStream(), "missing timestamp EOS");
    }
    {
        Graph g(loaded);
        Hr(g.media->Run(), "clock replacement Run");
        Wait([&] { return g.video->pin.count > 1; }, 4000, "clock initial frames");
        auto* fixture = new FixtureClock();
        ComPtr<IReferenceClock> clock;
        clock.Attach(fixture);
        Hr(g.filter->SetSyncSource(clock.Get()), "replace with different clock domain");
        auto previous = g.video->pin.count.load();
        Wait([&] { return g.video->pin.count > previous + 2; }, 4000, "frames after clock replacement");
        fixture->fail = true;
        Wait([&] { return Status(g.control.Get()).flags & ZP_STATUS_LOCAL_CLOCK; }, 4000,
             "failed clock QPC fallback");
        previous = g.video->pin.count.load();
        Wait([&] { return g.video->pin.count > previous + 2; }, 4000, "fallback remains live");
        Hr(g.filter->SetSyncSource(nullptr), "remove clock");
        auto expected = g.Send(1, false, true);
        Compare(expected, g.audio->pin.observations.back());
        // A peer may disconnect its own end first. No stale pin/allocator dereference follows.
        Hr(g.videoRef->Stop(), "stop one-sided peer");
        Hr(g.video->pin.Disconnect(), "one-sided video disconnect");
        Wait([&] { return Status(g.control.Get()).flags & ZP_STATUS_VIDEO_SUSPENDED; }, 4000,
             "peer loss reported");
        g.Send(2);
        Hr(g.videoPin->Disconnect(), "release captured disconnected peer");
    }
    for (bool topDown : {false, true}) {
        Graph g(loaded, false);
        ComPtr<IEnumMediaTypes> types;
        Hr(g.videoPin->EnumMediaTypes(&types), "stride types");
        AM_MEDIA_TYPE* proposed = nullptr;
        Check(types->Next(1, &proposed, nullptr) == S_OK, "stride proposal");
        std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> proposal(proposed, &DeleteMediaType);
        auto* info = reinterpret_cast<VIDEOINFOHEADER2*>(proposed->pbFormat);
        info->bmiHeader.biWidth = 336;
        info->bmiHeader.biHeight = topDown ? -180 : 180;
        info->bmiHeader.biSizeImage = 336 * 180 * 4;
        proposed->lSampleSize = info->bmiHeader.biSizeImage;
        Check(g.videoPin->QueryAccept(proposed) == S_OK, "padded surface accepted");
        info->bmiHeader.biWidth = 100;
        Check(g.videoPin->QueryAccept(proposed) == S_FALSE, "undersized stride rejected");
        info->bmiHeader.biWidth = 336;
        g.video = new Sink(true);
        g.videoRef = g.video;
        Hr(g.graph->AddFilter(g.videoRef.Get(), L"padded video sink"), "add padded sink");
        Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, proposed), "padded connection");
        Hr(g.media->Run(), "padded Run");
        Wait([&] { return g.video->pin.count > 2; }, 4000, "padded transport pixels");
        auto expected = g.Send(1);
        Compare(expected, g.audio->pin.observations.back());
    }
    {
        Graph g(loaded, false, false, true);
        Hr(g.media->Run(), "oversized format Run");
        ComPtr<IMediaSample> sample;
        Hr(g.source->pin.GetDeliveryBuffer(&sample, nullptr, nullptr, 0), "format buffer");
        Hr(sample->SetActualDataLength(0), "format length");
        auto incompatible = AudioType();
        incompatible.lSampleSize = 1000000;
        Hr(sample->SetMediaType(&incompatible), "larger-buffer format");
        Check(g.source->pin.Deliver(sample.Get()) == S_FALSE, "unsafe dynamic change soft rejection");
        Check(Status(g.control.Get()).lastAudioResult == VFW_E_TYPE_NOT_ACCEPTED,
              "format failure available via status");
        CMediaType retained;
        Hr(g.inputPin->ConnectionMediaType(&retained), "retained format");
        Check(retained.lSampleSize != incompatible.lSampleSize,
              "failed format leaves previous metadata intact");
        sample.Reset();
        auto expected = g.Send(1);
        Compare(expected, g.audio->pin.observations.back());
        Check(Status(g.control.Get()).lastAudioResult == S_OK, "valid audio recovers");
    }
    {
        Graph g(loaded);
        // A downstream callback may call Stop. It must not join its own worker.
        g.video->pin.onReceive = [&] { Hr(g.filter->Stop(), "reentrant Stop"); };
        Hr(g.media->Run(), "reentrant Run");
        Wait([&] { return Status(g.control.Get()).state == 0; }, 4000, "deferred reentrant Stop");
        Hr(g.media->Stop(), "settle reentrant Stop");
        Hr(g.media->Run(), "Run after deferred Stop");
        Wait([&] { return g.video->pin.count > 1; }, 4000, "reentrant recovery");
    }
    if (!faults) {
        auto filter = loaded.Create();
        ComPtr<IZPAudVizTestControl> injection;
        Check(filter.As(&injection) == E_NOINTERFACE, "production has no fault interface");
        return;
    }
    enum class FallbackCase { Initial, RefuseQuery, RefuseSample };
    for (auto scenario : {FallbackCase::Initial, FallbackCase::RefuseQuery, FallbackCase::RefuseSample}) {
        const bool initiallyCpu = scenario == FallbackCase::Initial;
        Graph g(loaded, false);
        auto config = ZPAudVizDefaultConfiguration();
        config.width = 720;
        config.height = 1280;
        config.viewportWidth = 180;
        config.viewportHeight = 320;
        Hr(g.control->SetConfiguration(&config), "portrait source and viewport");
        ComPtr<IZPAudVizTestControl> testing;
        Hr(g.filter.As(&testing), "CPU negotiation fault interface");
        g.video = new Sink(true);
        g.videoRef = g.video;
        g.video->pin.fixedVideoSize = scenario != FallbackCase::RefuseSample;
        g.video->pin.rejectAttachedResize = scenario == FallbackCase::RefuseSample;
        Hr(g.graph->AddFilter(g.videoRef.Get(), L"fixed-size video collector"), "add fixed-size renderer");
        if (initiallyCpu) Hr(testing->InjectFault(1), "GPU unavailable before connecting video");
        Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, nullptr), "negotiate initial video");
        if (!initiallyCpu) {
            Hr(g.media->Run(), "start fixed-size GPU renderer");
            Wait([&] { return g.video->pin.count > 0; }, 4000, "initial GPU picture");
            Hr(testing->InjectFault(1), "GPU unavailable while streaming");
            Wait([&] { auto s = Status(g.control.Get()); return (s.flags & ZP_STATUS_RECONNECT_REQUIRED) &&
                        (s.flags & ZP_STATUS_VIDEO_SUSPENDED); }, 4000, "declined live change requests reconnect");
            Check(Status(g.control.Get()).height == config.height, "rejected CPU size is not reported as delivered");
            auto expected = g.Send(0);
            Compare(expected, g.audio->pin.observations.back());
            Hr(g.media->Stop(), "stop for video reconnect");
            Hr(g.graph->Disconnect(g.videoPin.Get()), "disconnect GPU video output");
            Hr(g.graph->Disconnect(&g.video->pin), "disconnect fixed-size renderer");
            Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, nullptr), "reconnect native CPU format");
        }
        CMediaType type;
        Hr(g.videoPin->ConnectionMediaType(&type), "CPU format before streaming");
        Check(type.lSampleSize == 180 * 320 * 4, "allocate native portrait samples");
        auto before = g.video->pin.count.load();
        Hr(g.media->Run(), "run native portrait CPU");
        Wait([&] { return g.video->pin.count > before; }, 4000, "fixed-size renderer receives native CPU");
        auto s = Status(g.control.Get());
        Check(s.renderMode == 2 && s.width == 180 && s.height == 320, "native portrait status");
    }
    for (unsigned fault = 1; fault <= 5; ++fault) {
        std::cerr << "fault scenario " << fault << "\n";
        const bool resize = fault == 1 || fault == 2;
        Graph g(loaded, true, false, false, false, resize ? 1280 : 320, resize ? 720 : 180);
        ComPtr<IZPAudVizTestControl> injection;
        Hr(g.filter.As(&injection), "private test-only fault interface");
        if (fault == 1 || fault == 3)
            Hr(injection->InjectFault(fault), "startup fault");
        if (fault == 3) {
            Hr(g.media->Pause(), "failed video allocation Pause");
            Wait([&] { return Status(g.control.Get()).flags & ZP_STATUS_VIDEO_SUSPENDED; }, 4000,
                 "allocation suspended");
            for (int repeat = 0; repeat < 5; ++repeat)
                Hr(g.filter->Pause(), "repeat Pause with delivery-only session");
        }
        Hr(g.media->Run(), "fault Run");
        if (fault != 1 && fault != 3) {
            Wait([&] { return g.video->pin.count > 1; }, 4000, "video before fault");
            Hr(injection->InjectFault(fault), "runtime fault");
        }
        if (fault == 1) {
            Wait([&] { return Status(g.control.Get()).renderMode == 2 && g.video->pin.count > 2; }, 4000,
                 "CPU fallback");
            Check(Status(g.control.Get()).flags & ZP_STATUS_DEGRADED, "fallback reported");
        } else if (fault == 2) {
            Wait([&] { return Status(g.control.Get()).lastVideoResult == DXGI_ERROR_DEVICE_REMOVED; }, 4000,
                 "loss recorded");
            const auto previous = g.video->pin.count.load();
            Wait([&] { return g.video->pin.count > previous + 1; }, 4000, "device recovered");
            for (int loss = 0; loss < 2; ++loss) {
                const auto before = g.video->pin.count.load();
                Hr(injection->InjectFault(2), "repeated device loss");
                Wait([&] { return g.video->pin.count > before + 1; }, 4000, "repeated loss stays live");
            }
            Wait([&] { return Status(g.control.Get()).renderMode == 2; }, 4000,
                 "loss circuit breaker CPU fallback");
        } else if (fault == 3 || fault == 5) {
            Wait(
                [&] {
                    return (Status(g.control.Get()).flags & ZP_STATUS_VIDEO_SUSPENDED) &&
                           g.video->pin.eosCount;
                },
                4000, "unavailable video completes preroll");
        } else
            Wait([&] { return FAILED(Status(g.control.Get()).lastVideoResult); }, 4000,
                 "delivery failure recorded");
        if (resize) {
            Wait([&] { auto s = Status(g.control.Get()); return s.width == 640 && s.height == 360; },
                 4000, "startup and live CPU fallback publish native raster");
            CMediaType type;
            Hr(g.videoPin->ConnectionMediaType(&type), "native CPU connection");
            const auto* info = reinterpret_cast<const VIDEOINFOHEADER2*>(type.pbFormat);
            Check(info->rcSource.right == 640 && info->rcSource.bottom == 360 &&
                  type.lSampleSize == 640 * 360 * 4, "native CPU connection dimensions and bytes");
        }
        for (int i = 0; i < 30; ++i) {
            auto expected = g.Send(i);
            Compare(expected, g.audio->pin.observations.back());
        }
        Check(g.audio->pin.count == 30, "audio survives video fault");
        Hr(g.media->Stop(), "stop degraded session");
        Hr(g.media->Run(), "restart degraded session");
        const auto previous = g.video->pin.count.load();
        Wait([&] { return g.video->pin.count > previous + 1; }, 4000, "fresh session recovers");
        if (resize) {
            Wait([&] { auto s = Status(g.control.Get()); return s.renderMode == 1 && s.width == 1280 && s.height == 720; },
                 4000, "fresh GPU session restores requested wire dimensions");
        }
        ComPtr<IMediaEvent> events;
        Hr(g.graph.As(&events), "event observer");
        long code = 0;
        LONG_PTR a = 0, b = 0;
        while (events->GetEvent(&code, &a, &b, 0) == S_OK) {
            Check(code != EC_ERRORABORT, "recoverable video fault has no graph error event");
            events->FreeEventParams(code, a, b);
        }
    }
}
LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    return DefWindowProcW(hwnd, message, w, l);
}
#include "LifecycleCases.h"
#include "EffectCases.h"
#include "OrientationCases.h"
#include "AdaptiveCases.h"
#include "MpcOrientationCases.h"
#include "ViewportCases.h"
#include "ProjectMCases.h"
#include "PropertyPageCases.h"
#include "EffectLibraryCases.h"
#include "SettingsCases.h"
#include "OverlayCases.h"
#include "MpcPerformanceCases.h"
void RendererTest(Loaded& loaded, const std::wstring& renderer, int width, int height, int seconds,
                  bool nativeWindow = false) {
    Check((renderer == L"evr" || renderer == L"madvr" || renderer == L"mpcvr") && width > 0 && height > 0 &&
              seconds > 0 && seconds <= 3600,
          "renderer arguments");
    const auto resolutionLimit = (width > 2560 || height > 2560 || (width >= height && height > 1440))
                                     ? ZP_RESOLUTION_4K
                                     : ZP_RESOLUTION_1440P;
    Graph g(loaded, false, false, false, false, width, height, false, resolutionLimit);
    DXGI_ADAPTER_DESC adapterInfo{};
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        D3D_FEATURE_LEVEL obtained{};
        Hr(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                             &level, 1, D3D11_SDK_VERSION, &device, &obtained, &context),
           "identify default D3D11 adapter");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        Hr(device.As(&dxgi), "DXGI device");
        Hr(dxgi->GetAdapter(&adapter), "DXGI adapter");
        Hr(adapter->GetDesc(&adapterInfo), "adapter description");
    }
    g.audio->pin.collect = false;
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ZPAudVizTransportReview";
    RegisterClassW(&wc);
    const auto windowStyle = (nativeWindow ? WS_POPUP : WS_OVERLAPPEDWINDOW) | WS_VISIBLE;
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"ZP AudViz — transport prototype", windowStyle, 40,
                                  40, nativeWindow ? width : 960, nativeWindow ? height : 580, nullptr,
                                  nullptr, wc.hInstance, nullptr);
    Check(window != nullptr, "preview window");
    const GUID mad = {0xe1a8b82a, 0x32ce, 0x4b0d, {0xbe, 0x0d, 0xaa, 0x68, 0xc7, 0x72, 0xe4, 0x23}};
    const GUID mpc = {0x71f080aa, 0x8661, 0x4093, {0xb1, 0x5e, 0x4f, 0x69, 0x03, 0xe7, 0x7d, 0x0a}};
    const GUID id = renderer == L"evr" ? CLSID_EnhancedVideoRenderer : renderer == L"madvr" ? mad : mpc;
    ComPtr<IBaseFilter> output;
    Hr(CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&output)), "create renderer");
    if (renderer == L"evr") {
        ComPtr<IMFVideoRenderer> initialize;
        Hr(output.As(&initialize), "EVR initialization interface");
        Hr(initialize->InitializeRenderer(nullptr, nullptr), "EVR initialize default renderer");
    }
    Hr(g.graph->AddFilter(output.Get(), renderer.c_str()), "add renderer");
    ComPtr<IMFVideoDisplayControl> display;
    ComPtr<IVideoWindow> videoWindow;
    RECT destination{};
    GetClientRect(window, &destination);
    auto config = ZPAudVizDefaultConfiguration();
    config.width = width;
    config.height = height;
    config.viewportWidth = destination.right;
    config.viewportHeight = destination.bottom;
    config.resolutionLimit = resolutionLimit;
    Hr(g.control->SetConfiguration(&config), "configure actual viewport");
    const auto effective = Status(g.control.Get());
    Check(effective.width == static_cast<unsigned>(width) &&
              effective.height == static_cast<unsigned>(height),
          "benchmark uses the requested output size");
    if (renderer == L"evr") {
        ComPtr<IMFGetService> service;
        Hr(output.As(&service), "EVR services");
        Hr(service->GetService(MR_VIDEO_RENDER_SERVICE, IID_PPV_ARGS(&display)), "EVR display");
        Hr(display->SetVideoWindow(window), "EVR window");
        Hr(display->SetVideoPosition(nullptr, &destination), "EVR position");
    } else if (SUCCEEDED(output.As(&videoWindow))) {
        Hr(videoWindow->put_Owner(reinterpret_cast<OAHWND>(window)), "renderer owner");
        auto style = videoWindow->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS);
        if (style != E_NOTIMPL)
            Hr(style, "renderer style");
        Hr(videoWindow->SetWindowPosition(0, 0, destination.right, destination.bottom), "renderer size");
        auto visible = videoWindow->put_Visible(OATRUE);
        if (visible != E_NOTIMPL)
            Hr(visible, "renderer visible");
    }
    ComPtr<IEnumPins> pins;
    Hr(output->EnumPins(&pins), "renderer pins");
    ComPtr<IPin> input;
    for (;;) {
        ComPtr<IPin> pin;
        if (pins->Next(1, &pin, nullptr) != S_OK)
            break;
        PIN_DIRECTION direction{};
        Hr(pin->QueryDirection(&direction), "direction");
        if (direction == PINDIR_INPUT) {
            input = pin;
            break;
        }
    }
    Check(input != nullptr, "renderer input");
    auto connected = g.graph->ConnectDirect(g.videoPin.Get(), input.Get(), nullptr);
    if (FAILED(connected)) {
        ComPtr<IEnumMediaTypes> types;
        Hr(g.videoPin->EnumMediaTypes(&types), "video types");
        AM_MEDIA_TYPE* proposed = nullptr;
        int number = 0;
        while (types->Next(1, &proposed, nullptr) == S_OK) {
            std::cerr << "type " << number++ << " QueryAccept=0x" << std::hex << input->QueryAccept(proposed)
                      << " Connect=0x" << g.graph->ConnectDirect(g.videoPin.Get(), input.Get(), proposed)
                      << " allocator=0x" << Status(g.control.Get()).lastVideoResult << std::dec << "\n";
            DeleteMediaType(proposed);
        }
    }
    Hr(connected, "connect renderer RGB32");
    CMediaType type;
    Hr(g.videoPin->ConnectionMediaType(&type), "negotiated type");
    Hr(g.media->Run(), "renderer Run");
    const auto playStart = GetTickCount64();
    int sent = 0;
    const auto pump = [&] {
        const auto elapsed = GetTickCount64() - playStart;
        while (sent < static_cast<int>(elapsed / 10))
            g.Send(sent++, false, false, false);
    };
    Wait(
        [&] {
            pump();
            return GetTickCount64() - playStart >= 2000;
        },
        5000, "renderer warm-up");
    const auto before = Status(g.control.Get());
    ComPtr<IQualProp> quality;
    int drawnBefore = 0, droppedBefore = 0;
    if (SUCCEEDED(output->QueryInterface(IID_IQualProp, reinterpret_cast<void**>(quality.GetAddressOf())))) {
        quality->get_FramesDrawn(&drawnBefore);
        quality->get_FramesDroppedInRenderer(&droppedBefore);
    }
    FILETIME created{}, exited{}, kernelStart{}, userStart{}, kernelEnd{}, userEnd{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernelStart, &userStart);
    const auto start = GetTickCount64();
    Wait(
        [&] {
            const auto elapsed = GetTickCount64() - start;
            pump();
            return elapsed >= static_cast<ULONGLONG>(seconds) * 1000;
        },
        seconds * 1000 + 3000, "renderer interval");
    auto status = Status(g.control.Get());
    status.generated -= before.generated;
    status.delivered -= before.delivered;
    status.dropped -= before.dropped;
    status.audioSamples -= before.audioSamples;
    status.readbackNanoseconds -= before.readbackNanoseconds;
    status.copyNanoseconds -= before.copyNanoseconds;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernelEnd, &userEnd);
    const auto fileTime = [](FILETIME value) {
        ULARGE_INTEGER combined{};
        combined.LowPart = value.dwLowDateTime;
        combined.HighPart = value.dwHighDateTime;
        return combined.QuadPart;
    };
    const auto cpu100ns =
        fileTime(kernelEnd) + fileTime(userEnd) - fileTime(kernelStart) - fileTime(userStart);
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                         sizeof(memory));
    int drawn = -1, dropped = -1, averageRate = -1;
    if (quality) {
        quality->get_FramesDrawn(&drawn);
        quality->get_FramesDroppedInRenderer(&dropped);
        quality->get_AvgFrameRate(&averageRate);
        drawn -= drawnBefore;
        dropped -= droppedBefore;
    }
    std::wcout << L"{\"renderer\":\"" << renderer << L"\",\"bits\":" << sizeof(void*) * 8 << L",\"width\":"
               << width << L",\"height\":" << height << L",\"nativeWindow\":" << (nativeWindow ? 1 : 0)
               << L",\"adapterVendor\":" << adapterInfo.VendorId << L",\"adapterDevice\":"
               << adapterInfo.DeviceId << L",\"adapter\":\"" << adapterInfo.Description << L"\",\"seconds\":"
               << seconds << L",\"state\":" << status.state << L",\"generated\":" << status.generated
               << L",\"delivered\":" << status.delivered << L",\"filterDrops\":" << status.dropped
               << L",\"audioSamples\":" << status.audioSamples << L",\"queueMax\":" << status.maxQueueDepth
               << L",\"readbackNs\":" << status.readbackNanoseconds << L",\"copyNs\":"
               << status.copyNanoseconds << L",\"rendererDrawn\":" << drawn << L",\"rendererDrops\":"
               << dropped << L",\"rendererRate100\":" << averageRate << L",\"videoHRESULT\":"
               << status.lastVideoResult << L",\"videoInfo2\":"
               << (type.formattype == FORMAT_VideoInfo2 ? 1 : 0) << L",\"processPrivateBytes\":"
               << memory.PrivateUsage << L",\"processCpu100ns\":" << cpu100ns << L"}\n";
    Hr(g.media->Stop(), "renderer Stop");
    if (videoWindow) {
        videoWindow->put_Visible(OAFALSE);
        videoWindow->put_Owner(0);
    }
    DestroyWindow(window);
    Check(status.generated > 0 && status.delivered > 0, "renderer receives GPU samples");
    Check(status.state == 2 && (!quality || drawn > 0), "renderer reaches Run and presents frames");
    Check(!FAILED(status.lastVideoResult), "renderer video HRESULT");
}
void FileTest(Loaded& loaded, const wchar_t* filename, int seconds, bool insert) {
    Check(seconds > 0 && seconds <= 3600, "file duration");
    ComPtr<IGraphBuilder> graph;
    Hr(CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&graph)),
       "file graph");
    Hr(graph->RenderFile(filename, nullptr), "RenderFile");
    ComPtr<IPin> rendererInput, originalOutput;
    CMediaType originalType;
    ComPtr<IEnumFilters> filters;
    Hr(graph->EnumFilters(&filters), "file filters");
    for (;;) {
        ComPtr<IBaseFilter> filter;
        if (filters->Next(1, &filter, nullptr) != S_OK)
            break;
        FILTER_INFO info{};
        Hr(filter->QueryFilterInfo(&info), "file filter info");
        std::wcout << L"filter: " << info.achName << L"\n";
        if (info.pGraph)
            info.pGraph->Release();
        ComPtr<IEnumPins> pins;
        Hr(filter->EnumPins(&pins), "file pins");
        bool hasOutput = false;
        ComPtr<IPin> candidate;
        for (;;) {
            ComPtr<IPin> pin;
            if (pins->Next(1, &pin, nullptr) != S_OK)
                break;
            PIN_DIRECTION direction{};
            Hr(pin->QueryDirection(&direction), "file direction");
            if (direction == PINDIR_OUTPUT)
                hasOutput = true;
            else {
                CMediaType type;
                if (pin->ConnectionMediaType(&type) == S_OK && type.majortype == MEDIATYPE_Audio)
                    candidate = pin;
            }
        }
        if (!hasOutput && candidate)
            rendererInput = candidate;
    }
    Check(rendererInput != nullptr, "connected audio renderer");
    Hr(rendererInput->ConnectedTo(&originalOutput), "audio renderer upstream");
    Hr(rendererInput->ConnectionMediaType(&originalType), "original audio type");
    ComPtr<IBaseFilter> visualization;
    ComPtr<IZPAudVizControl> control;
    if (insert) {
        visualization = loaded.Create();
        Hr(visualization.As(&control), "file control");
        Hr(graph->AddFilter(visualization.Get(), L"ZP AudViz"), "add file visualization");
        auto input = Pin(visualization.Get(), L"input"), audio = Pin(visualization.Get(), L"audio");
        Hr(graph->Disconnect(originalOutput.Get()), "disconnect original output");
        Hr(graph->Disconnect(rendererInput.Get()), "disconnect renderer input");
        auto hr = graph->ConnectDirect(originalOutput.Get(), input.Get(), &originalType);
        if (SUCCEEDED(hr))
            hr = graph->ConnectDirect(audio.Get(), rendererInput.Get(), &originalType);
        if (FAILED(hr)) {
            graph->Disconnect(originalOutput.Get());
            graph->Disconnect(input.Get());
            graph->Disconnect(audio.Get());
            graph->Disconnect(rendererInput.Get());
            Hr(graph->ConnectDirect(originalOutput.Get(), rendererInput.Get(), &originalType),
               "restore original audio connection");
            Hr(hr, "insert into file graph");
        }
    }
    ComPtr<IMediaControl> media;
    Hr(graph.As(&media), "file control");
    Hr(media->Run(), "file Run");
    auto start = GetTickCount64();
    Wait([&] { return GetTickCount64() - start >= static_cast<ULONGLONG>(seconds) * 1000; },
         seconds * 1000 + 2000, "file playback");
    FILTER_STATE graphState{};
    const auto stateResult = media->GetState(0, reinterpret_cast<OAFilterState*>(&graphState));
    std::cout << "file graph state=" << graphState << " result=0x" << std::hex << stateResult << std::dec
              << "\n";
    Check(stateResult == S_OK && graphState == State_Running, "file graph reaches running state");
    if (control)
        std::cout << "filter pre-stop state=" << Status(control.Get()).state
                  << " samples=" << Status(control.Get()).audioSamples << "\n";
    Hr(media->Stop(), "file Stop");
    ComPtr<IMediaEvent> events;
    Hr(graph.As(&events), "file events");
    long code = 0;
    LONG_PTR a = 0, b = 0;
    bool failed = false;
    while (events->GetEvent(&code, &a, &b, 0) == S_OK) {
        if (code == EC_ERRORABORT) {
            std::cerr << "file graph EC_ERRORABORT 0x" << std::hex << a << std::dec << "\n";
            failed = true;
        }
        events->FreeEventParams(code, a, b);
    }
    Check(!failed, "file graph error");
    if (control) {
        auto status = Status(control.Get());
        std::cout << "{\"fileSmoke\":true,\"bits\":" << sizeof(void*) * 8 << ",\"seconds\":" << seconds
                  << ",\"audioSamples\":" << status.audioSamples << ",\"audioBytes\":" << status.audioBytes
                  << ",\"generated\":" << status.generated << "}\n";
        Check(status.audioSamples > 0, "decoded MP3 audio passed through");
    } else
        std::cout << "baseline playback completed\n";
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::cerr
            << "audviz_tests <absolute DLL> factory|graph|renderer [evr|madvr|mpcvr width height seconds]\n";
        return 2;
    }
    // The modal-dialog regression test runs on its own invisible desktop.
    if (!wcscmp(argv[2], L"library-use")) {
        const auto name = L"AudVizLibraryTest-" + std::to_wstring(GetCurrentProcessId());
        auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (!desktop || !SetThreadDesktop(desktop)) return 2;
    }
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com))
        return 2;
    Hr(MFStartup(MF_VERSION), "Media Foundation startup");
    int result = 0;
    try {
        Loaded loaded(argv[1]);
        std::wstring mode = argv[2];
        std::unique_ptr<MpcTestProfile> isolatedPreferences;
        if (mode != L"settings-peer" && mode != L"registration-catalog" && mode != L"mpc-throughput" && mode != L"mpc-orientation" && mode != L"projectm-mpc" && mode != L"renderer" && mode != L"file")
            isolatedPreferences = std::make_unique<MpcTestProfile>(11);
        if (mode == L"factory")
            FactoryTest(loaded);
        else if (mode == L"registration-catalog" && argc == 5)
            RegistrationCatalogTest(loaded, argv[3], argv[4]);
        else if (mode == L"settings-peer" && argc == 4)
            SettingsPeer(loaded,_wtoi(argv[3]));
        else if (mode == L"settings-cross" && argc == 4)
            CrossSettings(loaded,argv[3]);
        else if (mode == L"overlay") OverlayTest(loaded);
        else if (mode == L"settings-legacy") LegacySettingsTest(loaded);
        else if (mode == L"settings") SettingsTest(loaded);
        else if (mode == L"property-page")
            PropertyPageTest(loaded);
        else if ((mode == L"library-add" || mode == L"library-use" || mode == L"library-check") && argc == 4)
            EffectLibraryTest(loaded, mode, argv[3]);
        else if (mode == L"script-catalog" && argc == 4) {
            auto filter = loaded.Create();
            ComPtr<IZPAudVizEffects> effects;
            Hr(filter.As(&effects), "query installed effect catalog");
            ZPEffectCatalogInfo catalog{sizeof(catalog),1};
            Hr(effects->GetCatalog(&catalog), "enumerate installed scripts");
            Check(catalog.count==unsigned(_wtoi(argv[3])), "catalog belongs to loaded DLL directory");
            ZPEffectInfo last{sizeof(last),1};
            WCHAR name[128];
            unsigned required=0;
            Hr(effects->GetEffect(catalog.count-1,&last,name,unsigned(std::size(name)),&required),"installed effect identity");
            Check(last.id==(catalog.count==1 ? 1u : 20001u), "external ID exposed through COM");
        }
        else if (mode == L"graph")
            GraphTest(loaded);
        else if (mode == L"quality")
            QualityInterfaceTest(loaded);
        else if (mode == L"resilience" || mode == L"faults")
            ResilienceTest(loaded, mode == L"faults");
        else if (mode == L"analysis")
            AnalysisGraphTest(loaded);
        else if (mode == L"seeking")
            SeekingTest(loaded);
        else if (mode == L"boundaries")
            BoundaryTest(loaded);
        else if (mode == L"adaptive-gpu" || mode == L"adaptive-cpu") AdaptiveTest(loaded, mode == L"adaptive-cpu");
        else if (mode == L"viewport" || mode == L"viewport-cpu") ViewportTest(loaded, mode == L"viewport-cpu");
        else if (mode == L"display-config")
            DisplayConfigurationTest(loaded);
        else if (mode == L"projectm-user-pack") ProjectMUserPackTest(loaded);
        else if (mode == L"projectm-sync" && (argc == 3 || argc == 4))
            ProjectMGraphSync(loaded, argc == 4 ? std::stoul(argv[3], nullptr, 0) : 0xd04d0001u);
        else if (mode == L"effect-seek")
            EffectSeekTest(loaded);
        else if (mode == L"output-orientation" || mode == L"output-orientation-cpu")
            OutputOrientationTest(loaded, mode == L"output-orientation-cpu");
        else if (mode == L"projectm-mpc") MpcOrientationTest(loaded, 11, {}, MpcCheck::ProjectM);
        else if (mode == L"evr-viewport" || mode == L"madvr-viewport") RendererViewportTest(loaded, mode == L"evr-viewport");
        else if (mode == L"evr-adaptive" || mode == L"madvr-adaptive") RendererViewportTest(loaded, mode == L"evr-adaptive", true);
        else if (mode == L"mpc-adaptive") MpcOrientationTest(loaded, 11, {}, MpcCheck::Adaptive);
        else if (mode == L"mpc-viewport") MpcOrientationTest(loaded, 11, {}, MpcCheck::Viewport);
        else if (mode == L"mpc-script-viewport") MpcOrientationTest(loaded, 11, {}, MpcCheck::ScriptViewport);
        else if (mode == L"mpc-projectm-viewport") MpcOrientationTest(loaded, 11, {}, MpcCheck::ProjectMViewport);
        else if (mode == L"mpc-cpu-size") MpcOrientationTest(loaded, 11, {}, MpcCheck::CpuSize);
        else if (mode == L"mpc-orientation" && argc == 5)
            MpcOrientationTest(loaded, _wtoi(argv[3]), argv[4]);
        else if (mode == L"mpc-throughput" && (argc >= 8 && argc <= 11))
            MpcThroughputTest(loaded, _wtoi(argv[3]), _wtoi(argv[4]), _wtoi(argv[5]), _wtoi(argv[6]), argv[7],
                              argc >= 9 ? _wtoi(argv[8]) : ZP_EFFECT_BALANCED, argc >= 10 ? _wtoi(argv[9]) : 30, argc == 11 ? _wtoi(argv[10]) : 2160);
        else if (mode == L"effects" || mode == L"effects-faults")
            EffectInterfaceTest(loaded, mode == L"effects-faults");
        else if (mode == L"reload") {
            loaded.Close();
            for (unsigned i = 0; i < 8; ++i) {
                Loaded next(argv[1]);
                {
                    Graph graph(next, false, false, true);
                    Hr(graph.media->Run(), "module reload Run");
                    const auto expected = graph.Send(0);
                    Compare(expected, graph.audio->pin.observations.back());
                    Hr(graph.media->Stop(), "module reload Stop");
                }
                next.Close();
                Check(GetModuleHandleW(argv[1]) == nullptr, "audio-only DLL fully unmapped between reloads");
            }
        } else if (mode == L"lifecycle" && argc == 4)
            ResilienceTest(loaded, false, _wtoi(argv[3]));
        else if (mode == L"renderer" && argc == 7)
            RendererTest(loaded, argv[3], _wtoi(argv[4]), _wtoi(argv[5]), _wtoi(argv[6]));
        else if (mode == L"renderer" && argc == 8 && std::wstring(argv[7]) == L"native")
            RendererTest(loaded, argv[3], _wtoi(argv[4]), _wtoi(argv[5]), _wtoi(argv[6]), true);
        else if (mode == L"file" && argc == 6)
            FileTest(loaded, argv[3], _wtoi(argv[4]), std::wstring(argv[5]) == L"insert");
        else
            throw std::runtime_error("invalid command");
        loaded.Close();
        std::cout << "PASS\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        result = 1;
    }
    MFShutdown();
    CoUninitialize();
    return result;
}
