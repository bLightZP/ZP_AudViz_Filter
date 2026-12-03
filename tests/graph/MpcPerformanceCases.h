#pragma once

struct MpcFrameCounters {
    int drawn = -1, dropped = -1, rate100 = -1;
    bool available = false;
};
MpcFrameCounters ReadMpcCounters(IQualProp* quality) {
    MpcFrameCounters value;
    if (quality) {
        value.available = SUCCEEDED(quality->get_FramesDrawn(&value.drawn)) &&
                          SUCCEEDED(quality->get_FramesDroppedInRenderer(&value.dropped));
        if (FAILED(quality->get_AvgFrameRate(&value.rate100))) value.rate100 = -1;
    }
    return value;
}

// PCM is delivered only to the fixture collector. No audio renderer/device is
// instantiated. A documented 100-ms upstream queue keeps analysis available at
// the video PTS, as with a buffered DirectShow audio path.
void SendMpcBenchmarkAudio(Graph& g, unsigned index) {
    ComPtr<IMediaSample> sample;
    Hr(g.source->pin.GetDeliveryBuffer(&sample, nullptr, nullptr, 0), "benchmark PCM buffer");
    BYTE* bytes = nullptr;
    Hr(sample->GetPointer(&bytes), "benchmark PCM pointer");
    Check(sample->GetSize() >= 1920, "benchmark PCM capacity");
    constexpr double tau = 6.283185307179586;
    for (unsigned i = 0; i < 480; ++i) {
        const double t = (double(index) * 480 + i) / 48000;
        const double pulse = .35 + .6 * std::pow(std::max(0.0, std::sin(t * tau * 2)), 8);
        for (unsigned channel = 0; channel < 2; ++channel) {
            const double p = channel * .3;
            const auto value = static_cast<std::int16_t>(12000 * pulse *
                (.55 * std::sin(t * tau * 80 + p) + .3 * std::sin(t * tau * 700) +
                 .15 * std::sin(t * tau * 5000 - p)));
            std::memcpy(bytes + i * 4 + channel * 2, &value, 2);
        }
    }
    Hr(sample->SetActualDataLength(1920), "benchmark PCM length");
    REFERENCE_TIME begin = index * 100000ll, end = begin + 100000;
    Hr(sample->SetTime(&begin, &end), "benchmark PCM timestamps");
    Hr(sample->SetMediaType(nullptr), "benchmark PCM format");
    Hr(sample->SetSyncPoint(TRUE), "benchmark PCM sync");
    Hr(sample->SetDiscontinuity(FALSE), "benchmark PCM continuity");
    Hr(sample->SetPreroll(FALSE), "benchmark PCM preroll");
    Hr(g.source->pin.Deliver(sample.Get()), "silent benchmark PCM delivery");
}

struct MpcBackbuffer {
    unsigned width = 0, height = 0, nonblackSamples = 0;
};
MpcBackbuffer InspectMpcBackbuffer(MpcInspection* inspection) {
    void* dib = nullptr;
    unsigned bytes = 0;
    Hr(inspection->GetBin("displayedImage", &dib, &bytes), "read actual MPC backbuffer");
    std::unique_ptr<void, decltype(&LocalFree)> owner(dib, &LocalFree);
    Check(dib && bytes > sizeof(BITMAPINFOHEADER), "MPC benchmark backbuffer present");
    const auto* header = static_cast<const BITMAPINFOHEADER*>(dib);
    Check(header->biSize == sizeof(*header) && header->biBitCount == 32 && header->biWidth > 0,
          "MPC benchmark DIB format");
    MpcBackbuffer result{static_cast<unsigned>(header->biWidth),
                        static_cast<unsigned>(std::abs(header->biHeight)), 0};
    Check(std::uint64_t(result.width) * result.height * 4 + sizeof(*header) <= bytes,
          "MPC benchmark DIB length");
    const auto* pixels = static_cast<const BYTE*>(dib) + sizeof(*header);
    for (unsigned y = 0; y < result.height; y += 8)
        for (unsigned x = 0; x < result.width; x += 8) {
            const auto* p = pixels + (static_cast<std::size_t>(y) * result.width + x) * 4;
            result.nonblackSamples += p[0] > 4 || p[1] > 4 || p[2] > 4;
        }
    return result;
}

void MpcThroughputTest(Loaded& loaded, unsigned mode, unsigned firstId, unsigned lastId,
                       unsigned measureMilliseconds, const std::filesystem::path& csvPath,
                       unsigned qualityLevel, unsigned targetFps, unsigned height) {
    Check((mode == 9 || mode == 11) && firstId <= lastId && (height == 1440 || height == 2160) && (targetFps == 30 || targetFps == 60) && qualityLevel <= ZP_EFFECT_HIGH &&
          measureMilliseconds >= 1000 && measureMilliseconds <= 10000, "MPC throughput arguments");
    const unsigned width = height * 16 / 9;
    constexpr unsigned audioLeadMs = 100;
    const auto oldDpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct DpiRestore { DPI_AWARENESS_CONTEXT old; ~DpiRestore() {
        if (old) SetThreadDpiAwarenessContext(old); } } dpiRestore{oldDpi};
    MpcTestProfile profile(mode);
    OffscreenOrientationWindow window(width, height);
    Graph g(loaded, false, false, false, false, width, height, false, ZP_RESOLUTION_4K);
    g.audio->pin.collect = false;
    auto configuration = ZPAudVizDefaultConfiguration();
    configuration.width = configuration.viewportWidth = width;
    configuration.height = configuration.viewportHeight = height;
    configuration.fpsNumerator = targetFps;
    configuration.fpsDenominator = 1;
    configuration.resolutionLimit = ZP_RESOLUTION_4K;
    Hr(g.control->SetConfiguration(&configuration), "native 4K thirty-fps configuration");
    ComPtr<IBaseFilter> renderer;
    const GUID rendererId = {0x71f080aa, 0x8661, 0x4093, {0xb1,0x5e,0x4f,0x69,0x03,0xe7,0x7d,0x0a}};
    Hr(CoCreateInstance(rendererId, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&renderer)), "throughput MPC-VR");
    ComPtr<MpcInspection> inspection;
    ComPtr<IVideoWindow> videoWindow;
    Hr(renderer.As(&inspection), "throughput renderer inspection");
    Hr(renderer.As(&videoWindow), "throughput renderer window");
    const auto autoShow = videoWindow->put_AutoShow(OAFALSE);
    if (autoShow != E_NOTIMPL) Hr(autoShow, "throughput disable auto-show");
    Hr(videoWindow->put_Owner(reinterpret_cast<OAHWND>(window.value)), "throughput offscreen owner");
    const auto style = videoWindow->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS);
    if (style != E_NOTIMPL) Hr(style, "throughput child style");
    Hr(videoWindow->SetWindowPosition(0, 0, width, height), "native 4K renderer window");
    const auto visible = videoWindow->put_Visible(OATRUE);
    if (visible != E_NOTIMPL) Hr(visible, "throughput offscreen child visible");
    Hr(g.graph->AddFilter(renderer.Get(), L"offscreen MPC throughput"), "add throughput renderer");
    ComPtr<IEnumPins> pins;
    Hr(renderer->EnumPins(&pins), "throughput input enumeration");
    ComPtr<IPin> input;
    for (;;) {
        ComPtr<IPin> pin;
        if (pins->Next(1, &pin, nullptr) != S_OK) break;
        PIN_DIRECTION direction{};
        Hr(pin->QueryDirection(&direction), "throughput pin direction");
        if (direction == PINDIR_INPUT) { input = pin; break; }
    }
    Check(input != nullptr, "throughput renderer input");
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), input.Get(), nullptr), "direct 4K RGB32 to MPC-VR");
    ComPtr<IBasicVideo> basic;
    Hr(renderer.As(&basic), "throughput basic video");
    Hr(basic->SetDestinationPosition(0, 0, width, height), "native 4K output destination");
    int actualMode = 0;
    INT64 rendererVersion = 0;
    Hr(inspection->GetInt("renderType", &actualMode), "throughput actual renderer mode");
    Hr(inspection->GetInt64("version", &rendererVersion), "throughput renderer version");
    Check(actualMode == static_cast<int>(mode), "throughput mode selected");
    ComPtr<IQualProp> quality;
    // This older SDK interface has no __uuidof annotation.
    renderer->QueryInterface(IID_IQualProp, reinterpret_cast<void**>(quality.GetAddressOf()));
    // Optional; unavailable statistics remain -1 in the CSV.
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "throughput effect control");
    ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
    Hr(effects->GetCatalog(&catalog), "throughput effect catalog");
    std::vector<unsigned> ids;
    for (unsigned i = 0; i < catalog.count; ++i) {
        ZPEffectInfo info{sizeof(info), 1};
        WCHAR name[256]{};
        unsigned required = 0;
        Hr(effects->GetEffect(i, &info, name, 256, &required), "throughput effect metadata");
        if (info.id >= firstId && info.id <= lastId) ids.push_back(info.id);
    }
    Check(!ids.empty(), "throughput requested effects exist");
    if (csvPath.has_parent_path()) std::filesystem::create_directories(csvPath.parent_path());
    std::ofstream csv(csvPath);
    Check(csv.good(), "throughput CSV output");
    csv << "id,bits,mode,rendererVersion,quality,width,height,fpsNumerator,fpsDenominator,backbufferWidth,backbufferHeight,"
           "audioLeadMs,elapsedMs,generated,delivered,filterDrops,deliveredFps,rendererCounters,rendererDrawn,rendererDrops,"
           "rendererDrawnFps,rendererRate100,readbackNs,copyNs,analysisMode,renderMode,nonblackSamples,deliveryCadencePassed,"
           "rendererCadencePassed,physicalDisplayQualified,switchDrops,switchRendererDrops,switchFramesDrawn,switchElapsedMs\n";
    csv << std::fixed << std::setprecision(4);
    Hr(g.media->Run(), "start silent 4K pipeline");
    const auto playStart = GetTickCount64();
    unsigned sent = 0;
    auto pump = [&] {
        const auto through = GetTickCount64() - playStart + audioLeadMs;
        while (sent < through / 10) SendMpcBenchmarkAudio(g, sent++);
        Check(GetForegroundWindow() != window.value && !IsChild(window.value, GetForegroundWindow()),
              "throughput harness never owns foreground");
    };
    Wait([&] { pump(); return Status(g.control.Get()).delivered >= 12; }, 5000, "initial 4K presentation");
    bool allPassed = true;
    for (const auto id : ids) {
        const auto switchBefore = Status(g.control.Get());
        const auto switchRenderer = ReadMpcCounters(quality.Get());
        const auto switchTime = std::chrono::steady_clock::now();
        ZPEffectSelection selection{sizeof(selection), 1, id, qualityLevel, 1500,
                                   ZP_EFFECT_SEED_EXPLICIT, {}, 123, ZP_EFFECT_ANY_REVISION};
        std::uint64_t serial = 0;
        Hr(effects->SelectEffect(&selection, &serial), "throughput select effect");
        Wait([&] { pump(); const auto s = EffectStatus(effects.Get());
                   return s.completedSerial == serial && s.activeId == id && !s.pendingId; },
             10000, "throughput effect prepared");
        const auto warmup = GetTickCount64();
        Wait([&] { pump(); return GetTickCount64() - warmup >= 750; }, 3000, "throughput warmup");
        const auto before = Status(g.control.Get());
        const auto rendererBefore = ReadMpcCounters(quality.Get());
        const auto switchMs = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-switchTime).count();
        const auto switchDrops = before.dropped - switchBefore.dropped;
        const auto switchDrawn = rendererBefore.drawn - switchRenderer.drawn;
        const auto switchRenderDrops = rendererBefore.dropped - switchRenderer.dropped;
        allPassed &= switchDrops == 0 && (!rendererBefore.available || (switchRenderDrops == 0 &&
                        switchDrawn + 1.1 >= targetFps * switchMs / 1000.0));
        const auto begin = std::chrono::steady_clock::now();
        Wait([&] { pump(); return std::chrono::steady_clock::now() - begin >=
                                      std::chrono::milliseconds(measureMilliseconds); },
             measureMilliseconds + 3000, "throughput bounded interval");
        const auto after = Status(g.control.Get());
        const auto rendererAfter = ReadMpcCounters(quality.Get());
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        const auto image = InspectMpcBackbuffer(inspection.Get()); // Outside the timed interval.
        Check(image.width == width && image.height == height && image.nonblackSamples > 100,
              "populated native-size MPC output backbuffer");
        Check(after.width == width && after.height == height && after.fpsNumerator == targetFps &&
              after.fpsDenominator == 1 && after.renderMode == 1 &&
              !(after.flags & (ZP_STATUS_RESOLUTION_CAPPED | ZP_STATUS_DEGRADED | ZP_STATUS_VIDEO_SUSPENDED)),
              "4K GPU path retained without fallback");
        Check(after.analysisMode == ZP_ANALYSIS_REAL && !(after.flags & ZP_STATUS_AUDIO_FAULT),
              "benchmark uses analyzed PCM without an audio fault");
        const auto active = EffectStatus(effects.Get());
        Check(active.activeId == id && active.effectiveQuality == qualityLevel, "requested effect quality retained");
        const auto delivered = after.delivered - before.delivered;
        const auto dropped = after.dropped - before.dropped;
        const bool counters = rendererBefore.available && rendererAfter.available;
        const int drawn = counters ? rendererAfter.drawn - rendererBefore.drawn : -1;
        const int rendererDrops = counters ? rendererAfter.dropped - rendererBefore.dropped : -1;
        // Two-second counter windows have one-frame boundary quantization. This
        // is a paced-delivery check; it is not a physical-monitor FPS claim.
        const bool deliveryPassed = dropped == 0 && delivered + 1.1 >= targetFps * seconds;
        const int rendererPassed = counters ? (rendererDrops == 0 && drawn + 1.1 >= targetFps * seconds) : -1;
        allPassed &= deliveryPassed && (!counters || rendererPassed == 1);
        csv << id << ',' << sizeof(void*) * 8 << ',' << mode << ',' << rendererVersion << ',' << qualityLevel
            << ',' << after.width << ',' << after.height << ',' << after.fpsNumerator << ',' << after.fpsDenominator
            << ',' << image.width << ',' << image.height << ',' << audioLeadMs << ',' << seconds * 1000
            << ',' << after.generated - before.generated << ',' << delivered << ',' << dropped << ',' << delivered / seconds
            << ',' << counters << ',' << drawn << ',' << rendererDrops << ',' << (counters ? drawn / seconds : -1)
            << ',' << rendererAfter.rate100 << ',' << after.readbackNanoseconds - before.readbackNanoseconds
            << ',' << after.copyNanoseconds - before.copyNanoseconds << ',' << after.analysisMode << ',' << after.renderMode
            << ',' << image.nonblackSamples << ',' << deliveryPassed << ',' << rendererPassed << ",0," << switchDrops << ',' << switchRenderDrops << ',' << switchDrawn << ',' << switchMs << '\n';
        csv.flush();
        std::cout << "MPC4K id=" << id << " delivered=" << delivered << " drops=" << dropped
                  << " drawn=" << drawn << " rendererDrops=" << rendererDrops << " elapsed=" << seconds
                  << " cadence=" << deliveryPassed << '/' << rendererPassed << "\n";
    }
    Hr(g.media->Stop(), "stop silent 4K pipeline");
    Check(csv.good(), "throughput CSV complete");
    Check(allPassed, "one or more effects missed the requested offscreen cadence; see CSV");
}
