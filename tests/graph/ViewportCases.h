// Drive the presentation clock one interval at a time. This tests sample continuity
// across live format changes independently of desktop load or display refresh rate.
void ViewportTest(Loaded& loaded, bool cpu) {
    std::vector<REFERENCE_TIME> times;
    Graph g(loaded, false);
    ComPtr<IZPAudVizViewport> viewport;
    Hr(g.filter.As(&viewport), "viewport control");
    Hr(viewport->SetViewportSize(800, 450), "initial viewport");
    if (cpu) {
        ComPtr<IZPAudVizTestControl> faults;
        Hr(g.filter.As(&faults), "CPU test control");
        Hr(faults->InjectFault(1), "force startup CPU");
    }
    g.video = new Sink(true);
    g.videoRef = g.video;
    g.video->pin.onVideo = [&](REFERENCE_TIME time, const BYTE*, size_t) { times.push_back(time); };
    Hr(g.graph->AddFilter(g.videoRef.Get(), L"viewport collector"), "add viewport collector");
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, nullptr), "connect viewport collector");
    auto* manual = new FixtureClock;
    ComPtr<IReferenceClock> clock;
    clock.Attach(manual);
    manual->fixed = 0;
    ComPtr<IMediaFilter> graphClock;
    Hr(g.graph.As(&graphClock), "graph clock interface");
    Hr(graphClock->SetSyncSource(clock.Get()), "manual resize clock");
    Hr(g.media->Pause(), "resize preroll");
    Wait([&] { return g.video->pin.count >= 3; }, 6000, "three initial frames");
    Hr(viewport->SetViewportSize(615, 341), "resize while paused");
    Sleep(275);
    Check(Status(g.control.Get()).width == (cpu ? 640u : 800u), "held frame stays valid while paused");
    Hr(viewport->SetViewportSize(800, 450), "restore before resume");
    Hr(g.media->Run(), "start resize playback");
    Hr(g.filter->Run(0), "synchronized test origin");
    const auto initial = Status(g.control.Get());
    Check(initial.width == (cpu ? 640u : 800u) && initial.renderMode == (cpu ? 2u : 1u), "startup cap and path");
    const int segments = g.video->pin.segmentCount;
    int packet = 0;
    REFERENCE_TIME play = 0;
    const REFERENCE_TIME interval = 166667;
    auto tick = [&] {
        auto expected = g.SendTone(packet++);
        Compare(expected, g.audio->pin.observations.back());
        play = REFERENCE_TIME(packet) * 10000000 / 60;
        manual->fixed = play;
        const auto until = GetTickCount64() + 4000;
        while (g.video->pin.lastVideoStart < play - 2 && GetTickCount64() < until) Sleep(1);
        if (g.video->pin.lastVideoStart < play - 2) {
            const auto st = Status(g.control.Get());
            std::cerr << "viewport tick " << packet << " expected " << play << " got " << g.video->pin.lastVideoStart
                      << ", " << st.width << "x" << st.height << ", delivered=" << st.delivered
                      << " flags=" << st.flags << " hr=" << std::hex << st.lastVideoResult << "\n";
            Check(false, "next timed frame");
        }
        Sleep(8);
    };
    auto settle = [&](unsigned w, unsigned h, unsigned expectedW, unsigned expectedH) {
        Hr(viewport->SetViewportSize(w, h), "post new viewport");
        const auto until = GetTickCount64() + 4000;
        while (GetTickCount64() < until) {
            tick();
            const auto status = Status(g.control.Get());
            if (status.width == expectedW && status.height == expectedH) return;
        }
        Check(false, "settled wire dimensions");
    };
    for (unsigned i = 0; i < 24; ++i) {
        Hr(viewport->SetViewportSize(240 + i, 180 + i), "drag burst");
        tick();
        Check(Status(g.control.Get()).width == initial.width, "keeps prior wire size throughout drag");
    }
    Hr(viewport->SetViewportSize(0, 0), "minimize cancels pending resize");
    const auto hold = GetTickCount64() + 275;
    while (GetTickCount64() < hold) tick();
    Check(Status(g.control.Get()).width == initial.width, "minimize kept valid format");
    settle(275, 361, 275, 361);
    settle(5000, 200, cpu ? 640 : 2560, cpu ? 25 : 102);
    Check(Status(g.control.Get()).flags & ZP_STATUS_RESOLUTION_CAPPED, "resolution cap applied to viewing area");
    auto higherLimit = ZPAudVizDefaultConfiguration();
    higherLimit.resolutionLimit = ZP_RESOLUTION_4K;
    Check(g.control->SetConfiguration(&higherLimit) == S_OK, "change limit on running connection");
    const auto limitDeadline = GetTickCount64() + 4000;
    while (Status(g.control.Get()).resolutionLimit != ZP_RESOLUTION_4K && GetTickCount64() < limitDeadline) tick();
    Check(Status(g.control.Get()).resolutionLimit == ZP_RESOLUTION_4K &&
          Status(g.control.Get()).width == (cpu ? 640u : 3840u), "live limit uses last physical viewport");
    settle(323, 181, 323, 181);
    for (bool refuseSample : {false, true}) {
        g.video->pin.fixedVideoSize = !refuseSample;
        g.video->pin.rejectAttachedResize = refuseSample;
        Hr(viewport->SetViewportSize(431, refuseSample ? 251 : 253), "optional resize refusal");
        const auto until = GetTickCount64() + 450;
        while (GetTickCount64() < until) tick();
        const auto status = Status(g.control.Get());
        Check(status.width == 323 && status.height == 181 &&
              !(status.flags & (ZP_STATUS_RECONNECT_REQUIRED | ZP_STATUS_VIDEO_SUSPENDED)), "rejection kept working format");
    }
    g.video->pin.fixedVideoSize = g.video->pin.rejectAttachedResize = false;
    settle(400, 225, 400, 225);
    Check(g.video->pin.segmentCount == segments && !g.video->pin.eosCount &&
          g.audio->pin.count == packet, "continuous segment and every PCM packet preserved");
    Hr(g.media->Stop(), "finish viewport run");
    for (size_t i = 1; i < times.size(); ++i)
        Check(std::abs(times[i] - times[i - 1] - interval) <= 2, "continuous presentation timestamps through resize");
}

// Exercise the actual destination-size API on the installed DirectShow renderer.
void RendererViewportTest(Loaded& loaded, bool evr, bool adaptive = false) {
    OffscreenOrientationWindow window(320, 180);
    Graph g(loaded, false);
    ComPtr<IZPAudVizViewport> viewport;
    Hr(g.filter.As(&viewport), "viewport interface");
    Hr(viewport->SetViewportSize(320, 180), "initial viewport");
    const GUID mad = {0xe1a8b82a, 0x32ce, 0x4b0d, {0xbe,0x0d,0xaa,0x68,0xc7,0x72,0xe4,0x23}};
    ComPtr<IBaseFilter> output;
    Hr(CoCreateInstance(evr ? CLSID_EnhancedVideoRenderer : mad, nullptr, CLSCTX_INPROC_SERVER,
                        IID_PPV_ARGS(&output)), "installed resize renderer");
    ComPtr<IMFVideoDisplayControl> display;
    ComPtr<IVideoWindow> child;
    ComPtr<IBasicVideo> basic;
    if (evr) {
        ComPtr<IMFVideoRenderer> renderer;
        Hr(output.As(&renderer), "EVR interface");
        Hr(renderer->InitializeRenderer(nullptr, nullptr), "initialize EVR");
    }
    Hr(g.graph->AddFilter(output.Get(), L"offscreen resize renderer"), "add renderer");
    if (evr) {
        ComPtr<IMFGetService> service;
        Hr(output.As(&service), "EVR services");
        Hr(service->GetService(MR_VIDEO_RENDER_SERVICE, IID_PPV_ARGS(&display)), "EVR display");
        Hr(display->SetVideoWindow(window.value), "offscreen EVR destination");
    } else {
        Hr(output.As(&child), "renderer child");
        child->put_AutoShow(OAFALSE);
        Hr(child->put_Owner(reinterpret_cast<OAHWND>(window.value)), "offscreen owner");
        child->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS);
        Hr(output.As(&basic), "renderer dimensions");
    }
    auto move = [&](int w, int h) {
        RECT r{0, 0, w, h};
        Check(SetWindowPos(window.value, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE), "resize owner");
        if (display) Hr(display->SetVideoPosition(nullptr, &r), "resize EVR");
        else {
            Hr(child->SetWindowPosition(0, 0, w, h), "resize child");
            Hr(basic->SetDestinationPosition(0, 0, w, h), "renderer destination");
        }
        Hr(viewport->SetViewportSize(w, h), "notify filter");
    };
    ComPtr<IEnumPins> pins;
    ComPtr<IPin> pin;
    Hr(output->EnumPins(&pins), "renderer pins");
    while (pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_DIRECTION direction{};
        Hr(pin->QueryDirection(&direction), "renderer pin direction");
        if (direction == PINDIR_INPUT) break;
        pin.Reset();
    }
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), pin.Get(), nullptr), "connect resize renderer");
    move(320, 180);
    Hr(g.media->Run(), "renderer resize playback");
    Wait([&] { return Status(g.control.Get()).delivered >= 6; }, 7000, "initial renderer frames");
    if (adaptive) {
        return AdaptiveRenderer(g, window.value, [&](unsigned width, unsigned height) {
            SIZE actual{};
            if (display) display->GetNativeVideoSize(&actual, nullptr);
            else basic->GetVideoSize(&actual.cx, &actual.cy);
            return unsigned(actual.cx) == width && unsigned(actual.cy) == height;
        });
    }
    int packets = 0;
    auto tick = [&] {
        auto expected = g.SendTone(packets++);
        Compare(expected, g.audio->pin.observations.back());
        const auto until = GetTickCount64() + 15;
        Wait([&] { return GetTickCount64() >= until; }, 2000, "process resize messages");
    };
    const auto initial = Status(g.control.Get());
    for (int i = 1; i <= 20; ++i) {
        move(320 + 4*i, 180 + 2*i);
        tick();
        Check(Status(g.control.Get()).width == 320, "coalesced drag");
    }
    Check(Status(g.control.Get()).delivered > initial.delivered + 2, "renderer receives frames during drag");
    for (const auto size : {SIZE{400,220}, SIZE{1920,1080}, SIZE{224,336}, SIZE{320,180}}) {
        move(size.cx, size.cy);
        SIZE actual{};
        const auto until = GetTickCount64() + 2500;
        do {
            tick();
            if (display) display->GetNativeVideoSize(&actual, nullptr);
            else basic->GetVideoSize(&actual.cx, &actual.cy);
            const auto st = Status(g.control.Get());
            if (st.width == unsigned(size.cx) && st.height == unsigned(size.cy) &&
                actual.cx == size.cx && actual.cy == size.cy) break;
        } while (GetTickCount64() < until);
        const auto status = Status(g.control.Get());
        std::cout << "destination " << size.cx << "x" << size.cy << ", renderer " << actual.cx << "x"
                  << actual.cy << ", wire " << status.width << "x" << status.height << ", hr " << std::hex
                  << status.lastVideoResult << std::dec << ", flags " << status.flags << "\n";
        Check(status.width == unsigned(size.cx) && status.height == unsigned(size.cy) &&
              actual.cx == size.cx && actual.cy == size.cy, "renderer adopted settled viewport");
        const auto frames = status.delivered;
        Wait([&] { return Status(g.control.Get()).delivered >= frames+4; }, 4000, "renderer continues");
    }
    Check(!IsChild(window.value, GetForegroundWindow()) && GetForegroundWindow() != window.value, "offscreen resize");
    Hr(g.media->Stop(), "stop offscreen playback");
}
