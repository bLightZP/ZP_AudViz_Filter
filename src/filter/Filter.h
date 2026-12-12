#pragma once
#include <streams.h>
#include <wrl/client.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <memory>
#include "ZPAudViz.h"
#include "analysis/Analyzer.h"
#include "effects/State.h"
#include "filter/PropertyPage.h"
#include "filter/Preferences.h"
#ifdef ZP_TESTING
#include "filter/TestControl.h"
#endif

namespace zp {
class GpuScene;
class Filter;
class AudioInput final : public CBaseInputPin {
  public:
    AudioInput(Filter* owner, CCritSec* lock, HRESULT* hr);
    HRESULT CheckMediaType(const CMediaType* type) override;
    STDMETHODIMP GetAllocator(IMemAllocator** allocator) override;
    STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES* properties) override;
    STDMETHODIMP NotifyAllocator(IMemAllocator* allocator, BOOL readOnly) override;
    HRESULT BreakConnect() override;
    HRESULT CompleteConnect(IPin* pin) override;
    STDMETHODIMP ReceiveConnection(IPin* pin, const AM_MEDIA_TYPE* type) override;
    STDMETHODIMP Disconnect() override;
    HRESULT Detach() {
        CAutoLock guard(m_pLock);
        return DisconnectInternal();
    }
    bool CanShareAllocator(IMemAllocator* allocator) const noexcept {
        return allocator && offeredAllocator_.Get() == allocator;
    }
    void TakeMediaType(CMediaType& value) noexcept {
        std::swap(static_cast<AM_MEDIA_TYPE&>(m_mt), static_cast<AM_MEDIA_TYPE&>(value));
        IncrementTypeVersion();
    }
    STDMETHODIMP Receive(IMediaSample* sample) override;
    STDMETHODIMP BeginFlush() override;
    STDMETHODIMP EndFlush() override;
    STDMETHODIMP NewSegment(REFERENCE_TIME start, REFERENCE_TIME stop, double rate) override;
    STDMETHODIMP EndOfStream() override;
    IMemAllocator* Allocator() const noexcept { return m_pAllocator; }
    HRESULT ForwardQuality(Quality& quality);

  private:
    Filter* owner_;
    Microsoft::WRL::ComPtr<IMemAllocator> offeredAllocator_;
};
class AudioOutput final : public CBaseOutputPin, public IMediaSeeking {
  public:
    AudioOutput(Filter* owner, CCritSec* lock, HRESULT* hr);
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID iid, void** result) override;
    STDMETHODIMP GetCapabilities(DWORD* value) override;
    STDMETHODIMP CheckCapabilities(DWORD* value) override;
    STDMETHODIMP IsFormatSupported(const GUID* format) override;
    STDMETHODIMP QueryPreferredFormat(GUID* format) override;
    STDMETHODIMP GetTimeFormat(GUID* format) override;
    STDMETHODIMP IsUsingTimeFormat(const GUID* format) override;
    STDMETHODIMP SetTimeFormat(const GUID* format) override;
    STDMETHODIMP GetDuration(LONGLONG* value) override;
    STDMETHODIMP GetStopPosition(LONGLONG* value) override;
    STDMETHODIMP GetCurrentPosition(LONGLONG* value) override;
    STDMETHODIMP ConvertTimeFormat(LONGLONG* target, const GUID* targetFormat, LONGLONG source,
                                   const GUID* sourceFormat) override;
    STDMETHODIMP SetPositions(LONGLONG* current, DWORD currentFlags, LONGLONG* stop,
                              DWORD stopFlags) override;
    STDMETHODIMP GetPositions(LONGLONG* current, LONGLONG* stop) override;
    STDMETHODIMP GetAvailable(LONGLONG* earliest, LONGLONG* latest) override;
    STDMETHODIMP SetRate(double value) override;
    STDMETHODIMP GetRate(double* value) override;
    STDMETHODIMP GetPreroll(LONGLONG* value) override;
    HRESULT CheckMediaType(const CMediaType* type) override;
    HRESULT GetMediaType(int index, CMediaType* type) override;
    HRESULT DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* properties) override;
    HRESULT DecideAllocator(IMemInputPin* pin, IMemAllocator** allocator) override;
    HRESULT CompleteConnect(IPin* pin) override;
    STDMETHODIMP Connect(IPin* pin, const AM_MEDIA_TYPE* type) override;
    STDMETHODIMP Disconnect() override;
    HRESULT Detach() {
        CAutoLock guard(m_pLock);
        return DisconnectInternal();
    }
    IMemInputPin* Receiver() const noexcept { return m_pInputPin; }
    IMemAllocator* Allocator() const noexcept { return m_pAllocator; }
    HRESULT Requirements(ALLOCATOR_PROPERTIES* properties) noexcept;
    HRESULT NotifyOutputAllocator(IMemAllocator* allocator, BOOL readOnly) noexcept;
    HRESULT AcceptDynamic(const AM_MEDIA_TYPE* type) noexcept {
        Microsoft::WRL::ComPtr<IPin> peer;
        const auto hr = ConnectedTo(&peer);
        return FAILED(hr) ? hr : peer->QueryAccept(type);
    }
    void TakeMediaType(CMediaType& value) noexcept {
        std::swap(static_cast<AM_MEDIA_TYPE&>(m_mt), static_cast<AM_MEDIA_TYPE&>(value));
        IncrementTypeVersion();
    }
    STDMETHODIMP Notify(IBaseFilter*, Quality quality) override;

  private:
    Filter* owner_;
    HRESULT SeekingTarget(IMediaSeeking** target) noexcept;
};
class VideoOutput final : public CBaseOutputPin {
  public:
    VideoOutput(Filter* owner, CCritSec* lock, HRESULT* hr);
    HRESULT CheckMediaType(const CMediaType* type) override;
    HRESULT GetMediaType(int index, CMediaType* type) override;
    void SetSizeProposal(const ZPAudVizConfiguration* proposal) noexcept;
    HRESULT DecideBufferSize(IMemAllocator* allocator, ALLOCATOR_PROPERTIES* properties) override;
    HRESULT CompleteConnect(IPin* pin) override;
    HRESULT RememberMediaType(const CMediaType& type, const ZPAudVizConfiguration* acceptedSize = nullptr) noexcept;
    STDMETHODIMP Connect(IPin* pin, const AM_MEDIA_TYPE* type) override;
    STDMETHODIMP Disconnect() override;
    HRESULT Detach() {
        CAutoLock guard(m_pLock);
        return DisconnectInternal();
    }
    IMemAllocator* Allocator() const noexcept { return m_pAllocator; }
    IMemInputPin* Receiver() const noexcept { return m_pInputPin; }
    STDMETHODIMP Notify(IBaseFilter*, Quality) override { return S_OK; }

  private:
    Filter* owner_;
    ZPAudVizConfiguration sizeProposal_{};
};
class Filter final : public CBaseFilter,
                     public ISpecifyPropertyPages2,
                     public IPageSettings,
                     public IPageEffectLibrary,
                     public IZPAudVizControl,
                     public IZPAudVizViewport,
                     public IZPAudVizSettings,
                     public IZPAudVizEffects
#ifdef ZP_TESTING
    ,
                     public IZPAudVizTestControl
#endif
{
    CCritSec lock_;
    CCritSec videoLock_;
    bool resolutionCapped_ = false;

  public:
    explicit Filter(HRESULT* hr);
    ~Filter() override;
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID iid, void** result) override;
    int GetPinCount() override { return 3; }
    CBasePin* GetPin(int index) override;
    STDMETHODIMP Pause() override;
    STDMETHODIMP Run(REFERENCE_TIME start) override;
    STDMETHODIMP Stop() override;
    STDMETHODIMP SetSyncSource(IReferenceClock* clock) override;
    STDMETHODIMP SetViewportSize(uint32_t width, uint32_t height) override;
    bool TracksViewport() const noexcept { return viewportMode_; }
    STDMETHODIMP GetCapabilities(ZPAudVizCapabilities* value) override;
    STDMETHODIMP SetConfiguration(const ZPAudVizConfiguration* value) override;
    STDMETHODIMP GetPages(CAUUID* pages) override;
    STDMETHODIMP CreatePage(REFGUID clsid, IPropertyPage** page) override;
    STDMETHODIMP AddLibraryEffect(LPCWSTR path, unsigned* id, LPWSTR error, unsigned capacity) override;
    STDMETHODIMP RemoveLibraryEffect(unsigned id, LPWSTR error, unsigned capacity) override;
    STDMETHODIMP ReadPageSettings(PageSettings* settings) override;
    STDMETHODIMP ApplyPageSettings(const PageSettings& baseline, const PageSettings& edits) override;
    STDMETHODIMP GetStatus(ZPAudVizStatus* value) override;
    STDMETHODIMP GetCatalog(ZPEffectCatalogInfo* info) override;
    STDMETHODIMP GetEffect(std::uint32_t index, ZPEffectInfo* info, WCHAR* name, std::uint32_t capacity,
                           std::uint32_t* required) override;
    STDMETHODIMP GetParameter(std::uint32_t effectId, std::uint32_t index, ZPEffectParameterInfo* info,
                              WCHAR* name, std::uint32_t capacity, std::uint32_t* required) override;
    STDMETHODIMP GetPalette(std::uint32_t effectId, std::uint32_t index, ZPEffectPaletteInfo* info,
                            WCHAR* name, std::uint32_t capacity, std::uint32_t* required) override;
    STDMETHODIMP ReadSettings(uint32_t effectId, ZPSettingsSnapshot* snapshot) override;
    STDMETHODIMP CommitSettings(uint64_t expected, uint32_t count, const ZPSettingsEdit* edits, ZPSettingsResult* result) override;
    STDMETHODIMP RefreshSettings(ZPSettingsResult* result) override;
    STDMETHODIMP ManageEffects(HWND owner, uint32_t stagedId, ZPSettingsResult* result) override;
    STDMETHODIMP SelectEffect(const ZPEffectSelection* request, std::uint64_t* serial) override;
    STDMETHODIMP SetParameters(const ZPEffectParameterBatch* batch, const ZPEffectParameterValue* values,
                               std::uint64_t* serial) override;
    STDMETHODIMP GetParameters(std::uint32_t effectId, std::uint64_t* revision,
                               ZPEffectParameterValue* values, std::uint32_t capacity,
                               std::uint32_t* required) override;
    STDMETHODIMP ResetDefaults(std::uint32_t effectId, std::uint64_t revision,
                               std::uint64_t* serial) override;
    STDMETHODIMP GetEffectStatus(ZPEffectStatus* status) override;
    HRESULT ReceiveAudio(IMediaSample* sample) noexcept;
    HRESULT BeginBoundary() noexcept;
    HRESULT EndBoundary() noexcept;
    HRESULT Segment(REFERENCE_TIME start, REFERENCE_TIME stop, double rate) noexcept;
    HRESULT Eos() noexcept;
    AudioInput input;
    AudioOutput audio;
    VideoOutput video;
    ZPAudVizConfiguration configuration = ZPAudVizDefaultConfiguration();
    std::atomic<std::uint32_t> state{0};
    void VideoResult(HRESULT value) noexcept { videoResult_ = value; }
    std::recursive_mutex controlMutex;
    HRESULT DisconnectPin(unsigned pin) noexcept;
    void RefreshAudioRoute() noexcept;
    void VideoConnected() noexcept;
    ZPAudVizConfiguration ConfigurationSnapshot() noexcept;
    bool PreferCpuSize() const noexcept { return preferCpuSize_; }
    HRESULT ConnectVideo(IPin* peer, const AM_MEDIA_TYPE* type);
    bool Reentrant() const noexcept;
#ifdef ZP_TESTING
    STDMETHODIMP InjectFault(std::uint32_t kind) override;
    STDMETHODIMP ProbeAnalysis(std::int64_t time, std::uint32_t* mode, std::int64_t* analyzedThrough,
                               float* rms) override;
    STDMETHODIMP ProbeTiming(std::int64_t* time, std::int64_t* endpoint, std::uint64_t* epoch) override;
#endif

  private:
    Filter(HRESULT* hr, const prefs::Startup& saved);
    HRESULT Refresh(const prefs::Store& store, ZPSettingsResult& result);
    uint64_t appliedSettingsRevision_{};
    effects::State effects_;
    struct AudioRoute {
        Microsoft::WRL::ComPtr<IMemAllocator> incoming, outgoing;
        Microsoft::WRL::ComPtr<IMemInputPin> receiver;
        Microsoft::WRL::ComPtr<IPin> peer;
    };
    // Hand the initialized device to the worker after media-type negotiation.
    std::unique_ptr<GpuScene> preparedGpu_;
    HRESULT preparedGpuResult_ = S_FALSE;
    struct VideoSession {
        std::unique_ptr<GpuScene> preparedGpu;
        HRESULT preparedGpuResult = S_FALSE;
        Microsoft::WRL::ComPtr<IMemAllocator> allocator;
        Microsoft::WRL::ComPtr<IMemInputPin> receiver;
        Microsoft::WRL::ComPtr<IPin> peer;
        Microsoft::WRL::ComPtr<IBaseFilter> peerFilter;
        ZPAudVizConfiguration config{};
        std::shared_ptr<analysis::Analyzer> analyzer;
        std::shared_ptr<const CMediaType> mediaType;
        std::atomic<HRESULT> viewportReply{E_PENDING};
        bool bottomUp = true;
        std::uint32_t stride = 0, bytes = 0;
    };
    std::shared_ptr<AudioRoute> audioRoute_;
    std::shared_ptr<VideoSession> session_;
    std::shared_ptr<analysis::Analyzer> analyzer_;
    analysis::AudioFormat analysisFormat_;
    std::atomic<std::uint32_t> analysisMode_{0};
    std::mutex audioMutex_;
    std::recursive_mutex audioBoundaryMutex_; // Never taken by audio Receive.
    std::condition_variable audioIdle_;
    unsigned activeAudio_ = 0;
    std::uint64_t audioEpoch_ = 0;
    double segmentRate_ = 1;
    bool audioEnding_ = false;
    std::atomic<bool> timingEstimated_{false};
    void DrainAudio() noexcept;
    std::shared_ptr<AudioRoute> AudioSnapshot() noexcept;
    ZPAudVizConfiguration pendingConfiguration_{};
    ZPAudVizConfiguration requestedConfiguration_ = ZPAudVizDefaultConfiguration();
    // Fixed-size hosts can stage another format while this one is still connected.
    ZPAudVizConfiguration fixedConfiguration_ = ZPAudVizDefaultConfiguration();
    bool fixedCapped_ = false, connectedViewport_ = false;
    enum class StartupOutput { Host, Saved, Complete };
    std::atomic<StartupOutput> startupOutput_{StartupOutput::Host};
    HRESULT ConfigureOutput(ZPAudVizConfiguration candidate);
    // Raw destination size is per instance. The UI thread posts, the render worker consumes.
    std::atomic<bool> autoResolution_{true};
    std::atomic<bool> viewportMode_{false};
    uint32_t viewportWidth_ = 0, viewportHeight_ = 0, viewportLimit_ = ZP_RESOLUTION_1440P;
    std::atomic<uint64_t> viewportRevision_{0};
    std::atomic<uint64_t> viewportDue_{0};
    void ApplyViewport(ZPAudVizConfiguration& config) const noexcept;
    void AcceptSize(const ZPAudVizConfiguration& config) noexcept;
    bool pendingCapped_ = false, pendingConfigurationValid_ = false;
    void ApplyPending() noexcept;
    std::atomic<unsigned> controlRequests_{0};
    std::atomic<bool> controlScheduled_{false};
    void RequestControl(unsigned requests) noexcept;
    static void CALLBACK ControlCallback(PTP_CALLBACK_INSTANCE instance, void* context) noexcept;
    std::atomic<bool> stopping_{true}, flushing_{false}, eos_{false}, localClock_{false};
    std::atomic<bool> suspended_{false}, reconnectRequired_{false}, degraded_{false};
    std::atomic<std::uint32_t> faults_{0};
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<REFERENCE_TIME> runStart_{0}, endpoint_{0};
    std::atomic<REFERENCE_TIME> clockAnchor_{0}, qpcAnchor_{0};
    std::mutex clockMutex_;
    REFERENCE_TIME clockOffset_ = 0;
    REFERENCE_TIME clockLastRaw_ = 0;
    std::thread renderThread_, deliveryThread_, analysisThread_;
    std::mutex queueMutex_;
    std::condition_variable queueChanged_;
    struct Frame {
        Microsoft::WRL::ComPtr<IMediaSample> sample;
        std::uint64_t generation;
        std::shared_ptr<const CMediaType> mediaType;
        ZPAudVizConfiguration config;
        bool cpu, viewportProbe;
    };
    std::deque<Frame> queue_;
    bool inFlight_ = false, videoEosSent_ = false;
    std::atomic<bool> renderDone_{false};
    std::atomic<bool> renderAlive_{false};
    std::atomic<HRESULT> videoResult_{S_OK};
    std::atomic<HRESULT> audioResult_{S_OK};
    std::atomic<bool> preferCpuSize_{false}, connectedCpuSize_{false};
    std::atomic<std::uint32_t> renderMode_{0};
    std::atomic<std::uint64_t> generated_{0}, delivered_{0}, dropped_{0}, audioSamples_{0}, audioBytes_{0};
    std::atomic<std::uint64_t> readbackBusy_{0}, readbackNs_{0}, copyNs_{0}, maxQueue_{0};
    HRESULT StartWorkers() noexcept;
    void StopWorkers() noexcept;
    void RenderLoop(std::shared_ptr<VideoSession> session) noexcept;
    void DeliveryLoop(std::shared_ptr<VideoSession> session) noexcept;
    REFERENCE_TIME StreamNow() noexcept;
    REFERENCE_TIME StreamNowLocked() noexcept;
    void ResetTimeline() noexcept;
};
} // namespace zp
