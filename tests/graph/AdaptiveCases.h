// Optional installed-renderer check. Leave the destination untouched while the
// filter changes the source raster. All audio goes to the in-memory sink.
template<class Inspect>
void AdaptiveRenderer(Graph& g, HWND window, Inspect inspect) {
    ComPtr<IZPAudVizTestControl> faults;
    Hr(g.filter.As(&faults), "renderer load injection");
    Hr(faults->InjectFault(7), "renderer add work");
    int packet = 0;
    auto transition = [&](bool smaller) {
        unsigned last = 0;
        const auto until = GetTickCount64() + 15000;
        while (GetTickCount64() < until) {
            g.SendTone(packet++);
            const auto next = GetTickCount64() + 10;
            Wait([&] { return GetTickCount64() >= next; }, 1500, "message pump");
            const auto s = Status(g.control.Get());
            Check(!(s.flags & (ZP_STATUS_VIDEO_SUSPENDED | ZP_STATUS_RECONNECT_REQUIRED)), "live renderer");
            if (s.width != last) {
                last = s.width;
                std::cout << "source " << s.width << "x" << s.height << " result " << std::hex
                          << s.lastVideoResult << std::dec << "\n";
            }
            if ((smaller ? s.width < 320 : s.width == 320) && inspect(s.width, s.height)) {
                Wait([&] { return Status(g.control.Get()).delivered >= s.delivered + 4; }, 4000,
                     "renderer continues after adaptive change");
                return;
            }
        }
        Check(false, smaller ? "renderer accepts reduction" : "renderer accepts recovery");
    };
    transition(true);
    Hr(faults->InjectFault(8), "renderer release work");
    transition(false);
    Check(Status(g.control.Get()).audioSamples == unsigned(packet) &&
          GetForegroundWindow() != window && !IsChild(window, GetForegroundWindow()), "muted offscreen playback");
    Hr(g.media->Stop(), "finish adaptive renderer playback");
}

// Simulate completed frames with a rational clock, independently of the desktop load.
void ResolutionDecisions() {
    constexpr double period = 1e9 * 1001 / 60000;
    const zp::OutputSize landscape{3840, 2160}, portrait{1080, 1920};
    auto simulate = [&](zp::OutputSize size, zp::OutputSize maximum, double cadence, double load,
                        bool hitch = false) {
        zp::AdaptiveResolution controller;
        for (unsigned frame = 0; frame < 250; ++frame) {
            const double tick = frame * cadence + (hitch && frame >= 12 ? 9 : 0);
            auto change = controller.Observe(uint64_t(tick), uint64_t(1 + tick * period),
                                              uint64_t(load * period), period, size, maximum, false, false);
            if (change.width) return change;
        }
        return zp::OutputSize{};
    };
    Check(!simulate(landscape, landscape, 1, 1.5).width, "long pipeline latency at target is fine");
    Check(!simulate(landscape, landscape, 1, 1, true).width, "one missed burst is not sustained pressure");
    Check(!simulate(landscape, landscape, 1.25, 0.1).width, "non-render delay is ignored");
    const auto mild = simulate(landscape, landscape, 1.06, 1.04);
    Check(mild.width > 3600 && mild.width < 3840 && std::abs(int(mild.height) * 16 - int(mild.width) * 9) <= 8,
          "slight overload costs only a few percent of each dimension");
    const auto heavy = simulate(portrait, portrait, 2.0, 1.9);
    Check(heavy.width == 810 && heavy.height == 1440, "portrait aspect and bounded downward step");
    Check(!simulate({256, 144}, landscape, 2.0, 1.8).width, "raster floor");
    Check(!simulate(mild, landscape, 1, 0.94).width, "no oscillation near the limit");
    Check(simulate(mild, landscape, 1, 0.4).width == landscape.width, "recovery stops at ceiling");

    // A known pixel budget should converge close to the largest sustainable
    // raster, hold it without cycling, then return to full size on cheaper work.
    zp::AdaptiveResolution controller;
    auto size = landscape;
    unsigned transitions = 0;
    double tick = 0;
    for (unsigned frame = 0; frame < 1600; ++frame) {
        const double cost = (frame < 800 ? 1.55 : 0.46) * double(size.width) * size.height /
                            (double(landscape.width) * landscape.height);
        tick += std::max(1.0, cost);
        const auto change = controller.Observe(uint64_t(tick), uint64_t(tick * period),
                                               uint64_t(cost * period), period, size, landscape, false, false);
        if (change.width) {
            size = change;
            ++transitions;
        }
        if (frame == 799) {
            Check(size.width >= 2970 && size.width <= 3085 && transitions == 1 && cost <= 1.0,
                  "holds a near-optimal sustainable size");
        }
    }
    Check(size.width == landscape.width && transitions == 3, "gradual recovery without flapping");

    for (unsigned frame = 1; frame < 200; ++frame)
        Check(!controller.Observe(frame * 2, uint64_t(2 * frame * period), uint64_t(period),
                                  period, size, landscape, true, false).width,
              "renderer backpressure cannot trigger a reduction");
}

void AdaptiveTest(Loaded& loaded, bool cpu) {
    ResolutionDecisions();
    std::vector<REFERENCE_TIME> times;
    std::vector<size_t> sizes;
    Graph g(loaded, false);
    const unsigned fps = cpu ? 30000u : 60u;
    const unsigned denominator = cpu ? 1001u : 1u;
    if (cpu) {
        // Use a fractional cadence and a viewport-aware connection. Leave ample
        // idle headroom for software rendering on slower test machines.
        auto configuration = ZPAudVizDefaultConfiguration();
        configuration.fpsNumerator = fps;
        configuration.fpsDenominator = denominator;
        Hr(g.control->SetConfiguration(&configuration), "fractional target");
        ComPtr<IZPAudVizViewport> viewport;
        Hr(g.filter.As(&viewport), "adaptive viewport");
        Hr(viewport->SetViewportSize(320, 180), "initial viewport");
    }
    g.video = new Sink(true);
    g.videoRef = g.video;
    Hr(g.graph->AddFilter(g.videoRef.Get(), L"adaptive collector"), "add adaptive collector");
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, nullptr), "connect adaptive collector");
    ComPtr<IZPAudVizTestControl> faults;
    ComPtr<zp::IPageSettings> page;
    Hr(g.filter.As(&faults), "load injection");
    Hr(g.filter.As(&page), "live property controls");
    auto enable = [&](bool enabled) {
        zp::PageSettings before{};
        Hr(page->ReadPageSettings(&before), "read automatic resolution");
        auto after = before;
        after.autoResolution = enabled;
        Check(page->ApplyPageSettings(before, after) == S_OK, "toggle without reconnect");
    };
    if (cpu) Hr(faults->InjectFault(1), "use CPU fallback");
    g.video->pin.onVideo = [&](REFERENCE_TIME time, const BYTE*, size_t size) {
        times.push_back(time);
        sizes.push_back(size);
    };
    Hr(g.media->Run(), "start adaptive graph");
    Wait([&] { return g.video->pin.count > 5; }, 5000, "initial video");
    const auto segments = g.video->pin.segmentCount.load();
    const auto initial = Status(g.control.Get());
    Check(initial.renderMode == (cpu ? 2u : 1u) && initial.width == 320 && initial.fpsDenominator == denominator,
          "full initial resolution and target cadence");
    auto reduce = [&] {
        Hr(faults->InjectFault(7), "add pixel work");
        Wait([&] { return Status(g.control.Get()).width < 320; }, 6500, "sustained load reduces raster");
        const auto reduced = Status(g.control.Get());
        Check(reduced.width >= (cpu ? 128u : 256u) && reduced.height < 180 && reduced.fpsNumerator == fps &&
              reduced.fpsDenominator == denominator &&
              (reduced.flags & ZP_STATUS_RESOLUTION_CAPPED), "smaller raster retains the target rate");
        auto expected = g.SendTone(0);
        Compare(expected, g.audio->pin.observations.back());
    };
    reduce();
    Hr(faults->InjectFault(8), "remove expensive work");
    unsigned last = 0;
    Wait([&] {
        const auto s = Status(g.control.Get());
        if (s.width != last) {
            last = s.width;
            std::cout << "recovery raster " << s.width << "x" << s.height << ", flags " << s.flags << "\n";
        }
        return s.width == 320;
    }, 15000, "automatic recovery");
    reduce();
    enable(false);
    Wait([&] { return Status(g.control.Get()).width == 320; }, 3000, "restore on opt-out");
    Sleep(1300);
    const auto disabled = Status(g.control.Get());
    Check(disabled.width == 320 && disabled.fpsDenominator == (cpu ? 2002u : 1u) &&
          !(disabled.flags & ZP_STATUS_RESOLUTION_CAPPED), "fixed mode retains the original CPU policy");
    g.video->pin.rejectAttachedResize = cpu;
    g.video->pin.fixedVideoSize = !cpu;
    enable(true);
    Wait([&] { return Status(g.control.Get()).lastVideoResult == VFW_E_TYPE_NOT_ACCEPTED; },
         6000, "peer refuses optional change");
    const auto before = g.video->pin.count.load();
    Wait([&] { return g.video->pin.count > before + 5; }, 3000, "old format continues");
    const auto refused = Status(g.control.Get());
    Check(refused.width == 320 && !(refused.flags & (ZP_STATUS_VIDEO_SUSPENDED | ZP_STATUS_RECONNECT_REQUIRED)),
          "optional resize refusal is nonfatal");
    Check(segments == g.video->pin.segmentCount && !g.video->pin.eosCount, "no extra segment or EOS");
    Hr(g.media->Stop(), "stop adaptive graph");
    unsigned changes = 0;
    for (size_t i = 1; i < times.size(); ++i) {
        Check(times[i] > times[i - 1], "no duplicated or reversed sample timestamps");
        if (sizes[i] != sizes[i - 1]) ++changes;
    }
    Check(changes >= 4 && changes <= 7, "bounded transitions down and back");
}
