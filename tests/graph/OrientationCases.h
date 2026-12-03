#pragma once

// Models the renderer's one-shot allocator notification. Once consumed, the
// allocator does not repeat its media type after a worker or graph restart.
class OrientationAllocator final : public CMemAllocator {
    CMediaType changed_;
    std::atomic<bool> notify_{true};
  public:
    OrientationAllocator(const CMediaType& changed, HRESULT* hr)
        : CMemAllocator(NAME("orientation allocator"), nullptr, hr), changed_(changed) {}
    STDMETHODIMP GetBuffer(IMediaSample** sample, REFERENCE_TIME* begin,
                           REFERENCE_TIME* end, DWORD flags) override {
        auto hr = CMemAllocator::GetBuffer(sample, begin, end, flags);
        if (SUCCEEDED(hr) && notify_.exchange(false))
            hr = (*sample)->SetMediaType(&changed_);
        return hr;
    }
};
class OrientationSink final : public CBaseFilter {
    CCritSec lock_;
    HRESULT construction_ = S_OK;
  public:
    class Input final : public CBaseInputPin {
        CMediaType changed_;
      public:
        std::atomic<unsigned> count{0}, inverted{0}, changed{0}, rejected{0};
        std::atomic<bool> rejectNext{false};
        std::atomic<bool> inspectRibbon{true};
        Input(CBaseFilter* owner, CCritSec* lock, HRESULT* hr, const CMediaType& type)
            : CBaseInputPin(NAME("orientation input"), owner, lock, hr, L"input"), changed_(type) {}
        HRESULT CheckMediaType(const CMediaType* type) override {
            return type && type->subtype == MEDIASUBTYPE_RGB32 ? S_OK : VFW_E_TYPE_NOT_ACCEPTED;
        }
        STDMETHODIMP GetAllocator(IMemAllocator** allocator) override {
            if (!allocator) return E_POINTER;
            CAutoLock guard(m_pLock);
            if (!m_pAllocator) {
                HRESULT hr = S_OK;
                auto* created = new OrientationAllocator(changed_, &hr);
                if (FAILED(hr)) { delete created; return hr; }
                hr = created->QueryInterface(IID_IMemAllocator, reinterpret_cast<void**>(&m_pAllocator));
                if (FAILED(hr)) { delete created; return hr; }
            }
            *allocator = m_pAllocator;
            (*allocator)->AddRef();
            return S_OK;
        }
        STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES* p) override {
            if (!p) return E_POINTER;
            const auto* info = reinterpret_cast<const VIDEOINFOHEADER2*>(changed_.pbFormat);
            *p = {4, static_cast<LONG>(info->bmiHeader.biSizeImage), 1, 0};
            return S_OK;
        }
        STDMETHODIMP Receive(IMediaSample* sample) override {
            if (rejectNext.exchange(false)) {
                ++rejected;
                return E_FAIL; // Do not consume this sample's one-shot type notice.
            }
            AM_MEDIA_TYPE* attached = nullptr;
            auto hr = sample->GetMediaType(&attached);
            if (FAILED(hr)) return hr;
            if (attached) {
                const CMediaType next(*attached);
                hr = SetMediaType(&next);
                DeleteMediaType(attached);
                if (FAILED(hr)) return hr;
                ++changed;
            }
            BYTE* data = nullptr;
            hr = sample->GetPointer(&data);
            if (FAILED(hr)) return hr;
            const auto* info = reinterpret_cast<const VIDEOINFOHEADER2*>(m_mt.pbFormat);
            const auto& bitmap = info->bmiHeader;
            const auto stride = bitmap.biWidth * 4;
            const auto height = std::abs(bitmap.biHeight);
            const auto* top = data + (bitmap.biHeight > 0 ? height - 1 : 0) * stride;
            const auto* bottom = data + (bitmap.biHeight > 0 ? 0 : height - 1) * stride;
            // Unlit ribbon corners provide an asymmetric image, independent of
            // animated foreground geometry and without altering production art.
            if (inspectRibbon && bottom[(info->rcSource.right - 1) * 4] <= top[0] + 2)
                ++inverted;
            ++count;
            return S_OK;
        }
    } input;
    explicit OrientationSink(const CMediaType& changed)
        : CBaseFilter(NAME("orientation sink"), nullptr, &lock_, GUID_NULL),
          input(this, &lock_, &construction_, changed) {}
    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int index) override { return index == 0 ? &input : nullptr; }
};

void OutputOrientationTest(Loaded& loaded, bool cpu) {
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
        const bool topDown = (scenario & 1) == 0;
        Graph g(loaded, false, false, false, false, 320, 180);
        g.audio->pin.collect = false;
        CMediaType initial;
        ComPtr<IEnumMediaTypes> types;
        Hr(g.videoPin->EnumMediaTypes(&types), "orientation enum");
        AM_MEDIA_TYPE* proposed = nullptr;
        Check(types->Next(1, &proposed, nullptr) == S_OK, "orientation proposal");
        initial = *proposed;
        DeleteMediaType(proposed);
        reinterpret_cast<VIDEOINFOHEADER2*>(initial.pbFormat)->bmiHeader.biHeight = topDown ? 180 : -180;
        CMediaType changed(initial);
        auto* next = reinterpret_cast<VIDEOINFOHEADER2*>(changed.pbFormat);
        next->bmiHeader.biHeight = topDown ? -180 : 180;
        next->bmiHeader.biWidth = topDown ? 320 : 336;
        next->bmiHeader.biSizeImage = next->bmiHeader.biWidth * 180 * 4;
        changed.lSampleSize = next->bmiHeader.biSizeImage;
        auto* sink = new OrientationSink(changed);
        sink->input.rejectNext = scenario >= 2;
        ComPtr<IBaseFilter> sinkRef = sink;
        Hr(g.graph->AddFilter(sinkRef.Get(), L"orientation collector"), "orientation add");
        Hr(g.graph->ConnectDirect(g.videoPin.Get(), &sink->input, &initial), "orientation connect");
        if (cpu) {
            ComPtr<IZPAudVizTestControl> fault;
            Hr(g.filter.As(&fault), "orientation CPU probe");
            Hr(fault->InjectFault(1), "orientation CPU fallback");
        }
        Hr(g.media->Run(), "orientation initial Run");
        Wait([&] { return sink->input.count >= 5; }, 6000, "initial dynamic layout samples");
        Check(sink->input.changed > 0 && sink->input.inverted == 0, "initial dynamic layout upright");
        Check(sink->input.rejected == (scenario >= 2 ? 1u : 0u), "one-shot type rejection exercised");
        CMediaType accepted;
        Hr(g.videoPin->ConnectionMediaType(&accepted), "accepted dynamic output type");
        const auto acceptedHeight = reinterpret_cast<VIDEOINFOHEADER2*>(accepted.pbFormat)->bmiHeader.biHeight;
        std::cout << "dynamic initial=" << (topDown ? 180 : -180) << " accepted=" << acceptedHeight << "\n";
        // A seek restarts the video worker while MPC-VR keeps its accepted type.
        Hr(g.source->pin.DeliverBeginFlush(), "orientation seek BeginFlush");
        Hr(g.source->pin.DeliverEndFlush(), "orientation seek EndFlush");
        Hr(g.source->pin.DeliverNewSegment(10000000, 100000000, 1), "orientation seek NewSegment");
        auto before = sink->input.count.load();
        Wait([&] { return sink->input.count >= before + 5; }, 6000, "post-seek layout samples");
        Check(sink->input.inverted == 0, "dynamic layout retained after worker restart");
        Hr(g.media->Stop(), "orientation Stop");
        before = sink->input.count.load();
        if (cpu) {
            ComPtr<IZPAudVizTestControl> fault;
            Hr(g.filter.As(&fault), "orientation restart CPU probe");
            Hr(fault->InjectFault(1), "orientation restart CPU fallback");
        }
        Hr(g.media->Run(), "orientation second Run");
        Wait([&] { return sink->input.count >= before + 5; }, 6000, "post-stop layout samples");
        Check(sink->input.inverted == 0, "dynamic layout retained after Stop/Run");
        if (cpu) Check(Status(g.control.Get()).renderMode == 2, "CPU restart coverage");
        Check(acceptedHeight == next->bmiHeader.biHeight, "connection type exposes accepted orientation");
        Hr(g.media->Stop(), "orientation final Stop");
    }
}
