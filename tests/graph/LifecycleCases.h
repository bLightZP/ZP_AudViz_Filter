// Included inside GraphTests.cpp's fixture namespace. Software-only correctness
// cases: no display/driver/device-management APIs, playback or FPS measurements.
void SeekingTest(Loaded& loaded) {
    // qedit.h is absent from current SDKs; this is the OS Null Renderer class.
    constexpr GUID NullRenderer = {
        0xc1f400a4, 0x3f08, 0x11d3, {0x9f, 0x0b, 0x00, 0x60, 0x08, 0x03, 0x9e, 0x37}};
    Graph g(loaded, true, false, true, false, 160, 90, false, ZP_RESOLUTION_1440P, true);
    ComPtr<IMediaSeeking> seeking, unsupported;
    Hr(g.audioPin.As(&seeking), "audio seeking interface");
    Check(g.videoPin.As(&unsupported) == E_NOINTERFACE, "video cannot duplicate upstream seeking");
    Check(g.filter.As(&unsupported) == E_NOINTERFACE, "filter cannot add another seeking route");
    ComPtr<IUnknown> pinIdentity, seekIdentity;
    Hr(g.audioPin.As(&pinIdentity), "audio identity");
    Hr(seeking.As(&seekIdentity), "seek identity");
    Check(pinIdentity == seekIdentity, "seeking shares pin COM identity");
    DWORD caps = 0;
    Hr(seeking->GetCapabilities(&caps), "upstream capabilities");
    Check(caps == SeekingFixture::Caps, "capabilities preserved");
    caps |= AM_SEEKING_CanPlayBackwards;
    Check(seeking->CheckCapabilities(&caps) == S_FALSE && caps == SeekingFixture::Caps,
          "partial capability result preserved");
    GUID format{};
    Hr(seeking->QueryPreferredFormat(&format), "preferred format");
    Check(format == TIME_FORMAT_MEDIA_TIME, "time format forwarded");
    Hr(seeking->GetTimeFormat(&format), "current format");
    Hr(seeking->IsFormatSupported(&format), "supported format");
    Hr(seeking->IsUsingTimeFormat(&format), "using format");
    Hr(seeking->SetTimeFormat(&format), "set format");
    Check(seeking->IsFormatSupported(&TIME_FORMAT_FRAME) == S_FALSE, "unsupported time format preserved");
    LONGLONG duration = 0, current = 23000000, stop = 60000000, earliest = -1, latest = -1;
    Hr(seeking->GetDuration(&duration), "duration");
    Check(duration == 100000000, "upstream duration");
    Hr(seeking->SetPositions(&current, AM_SEEKING_AbsolutePositioning | AM_SEEKING_ReturnTime, &stop,
                             AM_SEEKING_AbsolutePositioning),
       "positions");
    Check(g.source->pin.seekCalls == 1 && current == 23000000, "one direct upstream seek");
    Hr(seeking->GetPositions(&current, &stop), "get positions");
    Hr(seeking->GetStopPosition(&stop), "stop position");
    Hr(seeking->GetCurrentPosition(&current), "current position");
    Check(current == 23000000 && stop == 60000000, "positions preserved");
    Hr(seeking->GetAvailable(&earliest, &latest), "available range");
    Check(earliest == 0 && latest == duration, "available range preserved");
    Hr(seeking->ConvertTimeFormat(&current, nullptr, 12345, nullptr), "convert time");
    Check(current == 12345, "conversion forwarded");
    Hr(seeking->GetPreroll(&current), "preroll");
    Check(current == 1234, "upstream preroll");
    for (const auto rate : {0.5, 2.0}) {
        Hr(seeking->SetRate(rate), "supported rate");
        double observed = 0;
        Hr(seeking->GetRate(&observed), "get rate");
        Check(observed == rate, "rate preserved");
    }
    Check(seeking->SetRate(4) == E_NOTIMPL, "unsupported upstream rate not advertised");
    g.source->pin.queryResult = E_ABORT;
    Check(seeking->GetDuration(&duration) == E_ABORT, "upstream failure preserved");
    g.source->pin.queryResult = S_OK;
    Check(seeking->GetDuration(nullptr) == E_POINTER, "pointer result forwarded");

    // Use real graph-manager traversal and OS Null Renderers while stopped.
    // Neither branch presents pixels or plays sound, and no D3D device starts.
    for (bool video : {false, true}) {
        auto& ref = video ? g.videoRef : g.audioRef;
        auto& output = video ? g.videoPin : g.audioPin;
        auto* sink = video ? g.video : g.audio;
        Hr(output->Disconnect(), "detach collector");
        Hr(sink->pin.Disconnect(), "detach collector peer");
        Hr(g.graph->RemoveFilter(ref.Get()), "remove collector");
        ref.Reset();
        Hr(CoCreateInstance(NullRenderer, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ref)),
           "null renderer");
        Hr(g.graph->AddFilter(ref.Get(), video ? L"null video" : L"null audio"), "add null renderer");
        ComPtr<IEnumPins> pins;
        Hr(ref->EnumPins(&pins), "null pins");
        ComPtr<IPin> input;
        Check(pins->Next(1, &input, nullptr) == S_OK, "null input");
        Hr(g.graph->ConnectDirect(output.Get(), input.Get(), nullptr), "connect null renderer");
    }
    ComPtr<IMediaSeeking> graphSeeking;
    Hr(g.graph.As(&graphSeeking), "graph seeking");
    auto before = g.source->pin.seekCalls.load();
    current = 33000000;
    Hr(graphSeeking->SetPositions(&current, AM_SEEKING_AbsolutePositioning, nullptr,
                                  AM_SEEKING_NoPositioning),
       "graph-wide seek");
    Check(g.source->pin.seekCalls == before + 1, "graph-wide seek reaches audio source once");
    before = g.source->pin.rateCalls;
    Hr(graphSeeking->SetRate(0.5), "graph-wide rate");
    Check(g.source->pin.rateCalls == before + 1, "graph-wide rate reaches audio source once");
    Hr(g.inputPin->Disconnect(), "seek input disconnect");
    caps = 0xffffffff;
    Check(seeking->GetCapabilities(&caps) == VFW_E_NOT_CONNECTED && caps == 0,
          "disconnected seeking has no capabilities");
    Hr(g.source->pin.Disconnect(), "seek source disconnect");
    auto type = AudioType();
    Hr(g.source->pin.Connect(g.inputPin.Get(), &type), "seek input reconnect");
    Hr(seeking->GetDuration(&duration), "seeking recovers after reconnect");

    // A query already in flight retains its old source while control detaches it.
    std::promise<void> release;
    auto ready = release.get_future().share();
    std::atomic<bool> entered{false}, timedOut{false};
    g.source->pin.beforePosition = [&] {
        entered = true;
        timedOut = ready.wait_for(std::chrono::seconds(3)) != std::future_status::ready;
    };
    auto query = std::async(std::launch::async, [&] {
        LONGLONG value = 0;
        return seeking->GetCurrentPosition(&value);
    });
    Wait([&] { return entered.load(); }, 2000, "retained seeking target");
    Hr(g.inputPin->Disconnect(), "detach while seeking query is active");
    release.set_value();
    Hr(query.get(), "old seeking target remains alive");
    Check(!timedOut, "seeking query does not block detach");
    Graph opaque(loaded, false);
    Hr(opaque.audioPin.As(&seeking), "stable seeking proxy interface");
    caps = 0xffffffff;
    Check(seeking->GetCapabilities(&caps) == E_NOINTERFACE && caps == 0,
          "unseekable upstream has no capabilities");
}

struct TimingProbe {
    LONGLONG now = 0, endpoint = 0;
    std::uint64_t epoch = 0;
};
TimingProbe Timing(IZPAudVizTestControl* probe) {
    TimingProbe value;
    Hr(probe->ProbeTiming(&value.now, &value.endpoint, &value.epoch), "timing probe");
    return value;
}
struct ReceiveGate {
    std::promise<void> release;
    std::shared_future<void> ready = release.get_future().share();
    std::atomic<bool> entered{false}, timedOut{false};
    void Enter() {
        entered = true;
        timedOut = ready.wait_for(std::chrono::seconds(3)) != std::future_status::ready;
    }
    void Open() { release.set_value(); }
};
void BoundaryTest(Loaded& loaded) {
    std::cerr << "boundary: segment callback\n";
    {
        Graph g(loaded, true, false, true, false, 160, 90);
        Hr(g.media->Run(), "segment callback Run");
        g.audio->pin.onSegment = [&] { Hr(g.filter->Stop(), "Stop from segment callback"); };
        Hr(g.source->pin.DeliverNewSegment(0, MAXLONGLONG, 1), "reentrant segment Stop");
        Wait([&] { return Status(g.control.Get()).state == 0; }, 4000, "segment callback Stop deferred");
        Hr(g.media->Stop(), "settle segment callback Stop");
    }
    {
        Graph g(loaded, false, false, true);
        ComPtr<IZPAudVizTestControl> probe;
        Hr(g.filter.As(&probe), "private timing interface");
        auto* raw = new FixtureClock;
        ComPtr<IReferenceClock> clock;
        clock.Attach(raw);
        raw->fixed = 0;
        ComPtr<IMediaFilter> graphClock;
        Hr(g.graph.As(&graphClock), "graph clock interface");
        Hr(graphClock->SetSyncSource(clock.Get()), "manual fixture clock");
        std::cerr << "boundary: clock, rate and timestamps\n";
        Hr(g.media->Run(), "boundary Run");
        Hr(g.filter->Run(1000000), "scheduled future Run");
        raw->fixed = 500000;
        Check(Timing(probe.Get()).now == 0, "visual clock holds before the scheduled Run start");
        raw->fixed = 1500000;
        Check(Timing(probe.Get()).now == 500000, "visual clock honors the scheduled Run origin");
        Hr(g.filter->Run(0), "manual clock origin");
        raw->fixed = 2000000;
        Check(Timing(probe.Get()).now == 2000000, "manual presentation time");
        Hr(g.filter->Pause(), "pause visual time");
        raw->fixed = 5000000;
        Check(Timing(probe.Get()).now == 2000000, "pause freezes time");
        Hr(g.filter->Run(3000000), "resume visual time");
        Check(Timing(probe.Get()).now == 2000000, "resume preserves position");
        raw->fixed = 6000000;
        Check(Timing(probe.Get()).now == 3000000, "resume advances from frozen time");
        raw->fail = true;
        auto previous = Timing(probe.Get()).now;
        Check(Status(g.control.Get()).flags & ZP_STATUS_LOCAL_CLOCK, "failed clock uses local continuation");
        raw->fixed = -2000000000000ll;
        raw->fail = false;
        auto current = Timing(probe.Get()).now;
        Check(current >= previous && current - previous < 500000, "clock recovery rebases without a jump");
        Hr(g.source->pin.DeliverBeginFlush(), "seek flush");
        Hr(g.source->pin.DeliverEndFlush(), "seek end flush");
        const auto epoch = Timing(probe.Get()).epoch;
        Hr(g.source->pin.DeliverNewSegment(90000000, 120000000, 2), "new media segment");
        auto time = Timing(probe.Get());
        Check(time.now == 0 && time.epoch > epoch,
              "new segment resets presentation time independently of media position");
        Check(g.audio->pin.segmentStart == 90000000 && g.audio->pin.segmentStop == 120000000 &&
                  g.audio->pin.segmentRate == 2,
              "audio segment preserved");
        auto expected = g.Send(0);
        Compare(expected, g.audio->pin.observations.back());
        Check(Timing(probe.Get()).endpoint == 100000, "timestamped endpoint");
        expected = g.Send(1, false, true);
        Compare(expected, g.audio->pin.observations.back());
        Check(Timing(probe.Get()).endpoint == 100000 + 1001ll * 10000000 / 192000 / 2,
              "untimed PCM duration advances endpoint");
        Check(Status(g.control.Get()).flags & ZP_STATUS_ESTIMATED_TIMING, "estimated timing reported");
        Hr(g.source->pin.DeliverNewSegment(0, MAXLONGLONG, 0.5), "slow segment");
        Check(!(Status(g.control.Get()).flags & ZP_STATUS_ESTIMATED_TIMING),
              "new segment clears estimated timing");
        ComPtr<IMediaSample> sample;
        Hr(g.source->pin.GetDeliveryBuffer(&sample, nullptr, nullptr, 0), "start-only sample");
        Hr(sample->SetActualDataLength(1920), "start-only PCM length");
        BYTE* payload = nullptr;
        Hr(sample->GetPointer(&payload), "start-only data");
        std::memset(payload, 0, 1920);
        REFERENCE_TIME start = 500000;
        Hr(sample->SetTime(&start, nullptr), "start-only timestamp");
        expected = Observe(sample.Get());
        Hr(g.source->pin.Deliver(sample.Get()), "start-only forwarding");
        Compare(expected, g.audio->pin.observations.back());
        Check(Timing(probe.Get()).endpoint == 700000, "start-only endpoint includes duration at 0.5x");
        Check(zp::PcmDuration(1920, 48000, 4, 2) == 50000 && zp::PcmDuration(1920, 48000, 4, 0.5) == 200000,
              "estimated PCM presentation duration follows playback rate");
        Check(zp::PcmDuration(1920, 48000, 4, std::numeric_limits<double>::denorm_min()) == 0,
              "unrepresentable duration cannot overflow");
        Check(g.source->pin.DeliverNewSegment(1, 0, 1) == E_INVALIDARG, "invalid segment rejected");
        const auto before = Timing(probe.Get());
        Check(g.source->pin.DeliverNewSegment(0, 1, std::numeric_limits<double>::quiet_NaN()) == E_INVALIDARG,
              "nonfinite rate rejected");
        Check(Timing(probe.Get()).epoch == before.epoch, "invalid boundary preserves session");
        Check(zp::SaturatingAdd(INT64_MAX, 1) == INT64_MAX &&
                  zp::SaturatingSubtract(INT64_MIN, 1) == INT64_MIN,
              "saturating clock arithmetic");
        Check(zp::FrameIndex(INT64_MAX, 240000, 1001) > 0, "bounded long-session frame index");
        raw->fixed = INT64_MAX;
        Hr(g.filter->SetSyncSource(clock.Get()), "extreme clock replacement");
        previous = Timing(probe.Get()).now;
        raw->fixed = INT64_MIN + 1;
        current = Timing(probe.Get()).now;
        Check(current >= previous && current - previous < 500000, "extreme clock delta cannot overflow");
    }
    {
        Graph g(loaded, false, false, true);
        std::cerr << "boundary: EOS ordering\n";
        Hr(g.media->Run(), "EOS ordering Run");
        g.audio->pin.collect = false;
        ReceiveGate gate;
        g.audio->pin.onReceive = [&] { gate.Enter(); };
        auto receive = std::async(std::launch::async, [&] { g.Send(0, false, false, false); });
        Wait([&] { return gate.entered.load(); }, 2000, "held audio Receive");
        auto eos = std::async(std::launch::async, [&] { return g.source->pin.DeliverEndOfStream(); });
        const auto pending = eos.wait_for(std::chrono::milliseconds(20));
        gate.Open();
        receive.get();
        Hr(eos.get(), "EOS after pending audio");
        Check(!gate.timedOut && pending == std::future_status::timeout, "EOS waits for preceding audio only");
        Check(g.audio->pin.eosCount == 1 && g.audio->pin.eosAtCount == 1, "audio precedes EOS exactly once");
        Hr(g.source->pin.DeliverEndOfStream(), "duplicate EOS");
        Check(g.audio->pin.eosCount == 1, "duplicate EOS coalesced");
        g.Send(1, false, false, false);
        Check(g.audio->pin.count == 1, "samples after EOS rejected");
    }
    {
        Graph g(loaded, false, false, true);
        ComPtr<IZPAudVizTestControl> probe;
        Hr(g.filter.As(&probe), "stale endpoint probe");
        std::cerr << "boundary: stale Receive\n";
        Hr(g.media->Run(), "old Receive Run");
        g.audio->pin.collect = false;
        ReceiveGate gate;
        g.audio->pin.onReceive = [&] { gate.Enter(); };
        auto old = std::async(std::launch::async, [&] { g.Send(1000, false, false, false); });
        Wait([&] { return gate.entered.load(); }, 2000, "old Receive held");
        Hr(g.source->pin.DeliverBeginFlush(), "invalidate held Receive");
        Hr(g.source->pin.DeliverEndFlush(), "resume after held Receive");
        Hr(g.source->pin.DeliverNewSegment(0, MAXLONGLONG, 1), "held Receive new epoch");
        g.Send(0, false, false, false);
        Check(Timing(probe.Get()).endpoint == 100000, "new epoch endpoint");
        gate.Open();
        old.get();
        Check(!gate.timedOut && Timing(probe.Get()).endpoint == 100000,
              "old Receive cannot overwrite new endpoint");
    }
    {
        Graph g(loaded, false, false, true);
        std::cerr << "boundary: cancelled EOS\n";
        Hr(g.media->Run(), "cancel EOS Run");
        g.audio->pin.collect = false;
        ReceiveGate gate;
        g.audio->pin.onReceive = [&] { gate.Enter(); };
        auto receive = std::async(std::launch::async, [&] { g.Send(0, false, false, false); });
        Wait([&] { return gate.entered.load(); }, 2000, "held Receive before EOS cancellation");
        auto eos = std::async(std::launch::async, [&] { return g.source->pin.DeliverEndOfStream(); });
        const auto pending = eos.wait_for(std::chrono::milliseconds(20));
        Hr(g.source->pin.DeliverBeginFlush(), "flush cancels pending EOS");
        const auto result = eos.get();
        gate.Open();
        receive.get();
        Check(!gate.timedOut && pending == std::future_status::timeout && result == S_FALSE,
              "flush releases EOS wait before Receive finishes");
        Check(g.audio->pin.eosCount == 0, "cancelled EOS cannot reach new segment");
        Hr(g.source->pin.DeliverEndFlush(), "cancelled EOS end flush");
        Hr(g.source->pin.DeliverNewSegment(0, MAXLONGLONG, 1), "cancelled EOS restart");
        g.Send(1, false, false, false);
        Hr(g.source->pin.DeliverEndOfStream(), "fresh EOS after cancellation");
        Check(g.audio->pin.eosCount == 1, "fresh session completes after EOS cancellation");
    }
    // GPU/CPU output stays on presentation time (rate 1) while the unchanged
    // audio branch receives the source's media segment rates.
    {
        Graph g(loaded, true, false, true, false, 160, 90);
        ComPtr<IZPAudVizTestControl> probe;
        std::cerr << "boundary: paused rate segments\n";
        Hr(g.filter.As(&probe), "segment output probe");
        Hr(probe->InjectFault(1), "small CPU correctness path");
        Hr(g.media->Pause(), "segment paused preroll");
        Wait([&] { return g.video->pin.count >= 3; }, 4000, "bounded paused preroll");
        auto frozen = Timing(probe.Get()).now;
        Check(frozen == 0 && Status(g.control.Get()).generated <= 3, "paused animation remains bounded");
        for (const auto rate : {0.5, 2.0}) {
            const auto segments = g.video->pin.segmentCount.load();
            Hr(g.source->pin.DeliverBeginFlush(), "rate flush");
            Hr(g.source->pin.DeliverEndFlush(), "rate end flush");
            Hr(g.source->pin.DeliverNewSegment(50000000, 60000000, rate), "source rate segment");
            Wait([&] { return g.video->pin.segmentCount > segments && g.video->pin.count >= 3; }, 4000,
                 "video segment restarts");
            Check(g.audio->pin.segmentRate == rate && g.video->pin.segmentRate == 1 &&
                      g.video->pin.segmentStart == 0,
                  "audio media rate and video presentation rate stay separate");
            auto expected = g.Send(0);
            Compare(expected, g.audio->pin.observations.back());
        }
        Hr(g.source->pin.DeliverEndOfStream(), "short paused EOS");
        Wait([&] { return g.video->pin.eosCount == 1; }, 4000, "paused short segment completes");
    }
    {
        Graph g(loaded, true, false, true, false, 160, 90);
        ComPtr<IZPAudVizTestControl> probe;
        std::cerr << "boundary: queued EOS\n";
        Hr(g.filter.As(&probe), "queued EOS probe");
        Hr(probe->InjectFault(1), "queued EOS CPU path");
        Hr(g.sourceRef->Pause(), "queued EOS source Pause");
        Hr(g.audioRef->Pause(), "queued EOS audio Pause");
        // Keep only the video peer stopped while the filter prepares its queue.
        Hr(g.filter->Pause(), "queued EOS filter Pause");
        Wait([&] { return Status(g.control.Get()).generated >= 2; }, 4000, "prepared video queue");
        Check(g.video->pin.count == 0, "stopped peer has received no video");
        auto expected = g.Send(0);
        Compare(expected, g.audio->pin.observations.back());
        Hr(g.source->pin.DeliverEndOfStream(), "queued short EOS");
        Hr(g.videoRef->Run(0), "release queued video");
        Wait([&] { return g.video->pin.eosCount == 1; }, 4000, "queued EOS finishes");
        Check(g.video->pin.count == 1 && g.video->pin.lastVideoStart == 0 &&
                  g.video->pin.lastVideoStop == 100000,
              "already queued frames clip/discard at the final audio endpoint");
        std::cerr << "boundary: queued EOS verified\n";
    }
}

void DisplayConfigurationTest(Loaded& loaded) {
    Check(zp::AllocatorFits({4, 3840 * 2160 * 4, 1, 0}, true), "optional 4K four-buffer pool fits guard");
    Check(!zp::AllocatorFits({INT32_MAX, INT32_MAX, 1, 0}, true),
          "extreme allocator request rejected arithmetically");
    Check(!zp::AllocatorFits({16, 16 * 1024 * 1024, 4096, 1024}, true), "aggregate padded allocator budget");
    Check(!zp::AllocatorFits({4, 4096, 0, 0}), "invalid allocator alignment rejected");
    {
        Graph bounded(loaded, false, false, true, false, 160, 90);
        Hr(bounded.media->Run(), "allocator guard Run");
        bounded.video = new Sink(true);
        bounded.videoRef = bounded.video;
        bounded.video->pin.videoRequirements = {INT32_MAX, INT32_MAX, 1, 0};
        Hr(bounded.graph->AddFilter(bounded.videoRef.Get(), L"excessive allocator collector"),
           "add bounded collector");
        Check(FAILED(bounded.videoPin->Connect(&bounded.video->pin, nullptr)),
              "oversized pool cannot connect");
        auto expected = bounded.Send(0);
        Compare(expected, bounded.audio->pin.observations.back());
        Check(bounded.audio->pin.count == 1, "allocator rejection leaves audio healthy");
    }
    Graph g(loaded, true, false, true, false, 160, 90);
    Hr(g.media->Run(), "configuration Run");
    Wait([&] { return g.video->pin.count > 0; }, 4000, "initial configured video");
    for (const auto dimensions : {std::pair{90u, 160u}, std::pair{240u, 100u}, std::pair{160u, 90u}}) {
        const auto before = Status(g.control.Get());
        auto config = ZPAudVizDefaultConfiguration();
        config.width = dimensions.first;
        config.height = dimensions.second;
        config.viewportWidth = dimensions.first / 2;
        config.viewportHeight = dimensions.second / 2;
        config.fpsNumerator = 30000;
        config.fpsDenominator = 1001;
        Check(g.control->SetConfiguration(&config) == ZP_S_RECONNECT_REQUIRED,
              "host metadata change retained pending");
        Check(Status(g.control.Get()).width == before.width, "connected output remains valid");
        auto expected = g.Send(0);
        Compare(expected, g.audio->pin.observations.back());
        Hr(g.videoPin->Disconnect(), "detach video for metadata change");
        Hr(g.videoRef->Stop(), "stop video collector");
        Hr(g.video->pin.Disconnect(), "detach video collector");
        Check(Status(g.control.Get()).width == dimensions.first &&
                  Status(g.control.Get()).height == dimensions.second,
              "simulated portrait/ultrawide metadata applied");
        Hr(g.videoPin->Connect(&g.video->pin, nullptr), "reconnect configured video");
        Hr(g.videoRef->Run(0), "resume configured collector");
        const auto count = g.video->pin.count.load();
        Wait([&] { return g.video->pin.count > count; }, 4000, "reconfigured video resumes");
        expected = g.Send(1);
        Compare(expected, g.audio->pin.observations.back());
        Check(Status(g.control.Get()).fpsNumerator == 30000 && Status(g.control.Get()).fpsDenominator == 1001,
              "rational cadence configuration retained");
    }
    Hr(g.media->Stop(), "configuration race Stop");
    Hr(g.videoPin->Disconnect(), "configuration race detach");
    Hr(g.video->pin.Disconnect(), "configuration race peer detach");
    auto writer = std::async(std::launch::async, [&] {
        for (unsigned i = 0; i < 64; ++i) {
            auto config = ZPAudVizDefaultConfiguration();
            config.width = i % 2 ? 160 : 90;
            config.height = i % 2 ? 90 : 160;
            Hr(g.control->SetConfiguration(&config), "concurrent host metadata");
        }
    });
    for (unsigned i = 0; i < 64; ++i) {
        ComPtr<IEnumMediaTypes> types;
        Hr(g.videoPin->EnumMediaTypes(&types), "concurrent media proposals");
        AM_MEDIA_TYPE* raw = nullptr;
        Check(types->Next(1, &raw, nullptr) == S_OK, "concurrent media proposal");
        std::unique_ptr<AM_MEDIA_TYPE, decltype(&DeleteMediaType)> type(raw, &DeleteMediaType);
        const auto* info = reinterpret_cast<const VIDEOINFOHEADER2*>(raw->pbFormat);
        Check((info->bmiHeader.biWidth == 160 && info->bmiHeader.biHeight == 90) ||
                  (info->bmiHeader.biWidth == 90 && info->bmiHeader.biHeight == 160),
              "configuration snapshot cannot tear");
    }
    writer.get();
}
