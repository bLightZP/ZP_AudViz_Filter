// Tiny uncompressed A/V source with a known background, moving stripe and stereo PCM.
// Its two splitter outputs stay independently connected for the whole test.
struct OverlayFixture {
    static constexpr int width = 160, height = 90;
    std::filesystem::path path;
    OverlayFixture() {
        wchar_t dir[MAX_PATH], file[MAX_PATH];
        Check(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"zpv", 0, file), "temporary A/V fixture");
        path = file;
        AVIFileInit();
        PAVIFILE avi{};
        PAVISTREAM video{}, audio{};
        try {
            CLSID aviClass{0x00020000, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}}; // CLSID_AVIFile in vfw.h
            Hr(AVIFileOpenW(&avi, file, OF_WRITE | OF_CREATE, &aviClass), "open fixture AVI");
            AVISTREAMINFOW stream{};
            stream.fccType = streamtypeVIDEO;
            stream.dwScale = 1;
            stream.dwRate = 10;
            SetRect(&stream.rcFrame, 0, 0, width, height);
            Hr(AVIFileCreateStreamW(avi, &video, &stream), "create source picture");
            BITMAPINFOHEADER bmp{sizeof(bmp), width, height, 1, 32, BI_RGB, width * height * 4};
            Hr(AVIStreamSetFormat(video, 0, &bmp, sizeof(bmp)), "source RGB32 format");
            WAVEFORMATEX pcm{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
            stream = {};
            stream.fccType = streamtypeAUDIO;
            stream.dwScale = 4;
            stream.dwRate = 192000;
            stream.dwSampleSize = 4;
            Hr(AVIFileCreateStreamW(avi, &audio, &stream), "create selected audio");
            Hr(AVIStreamSetFormat(audio, 0, &pcm, sizeof(pcm)), "source PCM format");
            std::vector<unsigned> pixels(width * height);
            std::vector<short> samples(4800 * 2);
            for (size_t i = 0; i < samples.size(); ++i)
                samples[i] = short((i % 32) * 127);
            for (int n = 0; n < 300; ++n) {
                std::fill(pixels.begin(), pixels.end(), 0xffc03070);
                for (int y = 0; y < 8; ++y)
                    pixels[y * width + n % width] = 0xffffffff;
                Hr(AVIStreamWrite(video, n, 1, pixels.data(), width * height * 4, AVIIF_KEYFRAME, nullptr,
                                  nullptr),
                   "write picture");
                Hr(AVIStreamWrite(audio, n * 4800, 4800, samples.data(), 19200, 0, nullptr, nullptr),
                   "write PCM");
            }
        } catch (...) {
            if (audio)
                AVIStreamRelease(audio);
            if (video)
                AVIStreamRelease(video);
            if (avi)
                AVIFileRelease(avi);
            AVIFileExit();
            DeleteFileW(file);
            throw;
        }
        AVIStreamRelease(audio);
        AVIStreamRelease(video);
        AVIFileRelease(avi);
        AVIFileExit();
    }
    ~OverlayFixture() { DeleteFileW(path.c_str()); }
};
struct OverlaySurface {
    int width = OverlayFixture::width, height = OverlayFixture::height;
    std::mutex mutex;
    std::vector<unsigned> latest, painted;
    BITMAPINFO bitmap{};
    HWND layer{};
    bool posted{}, holdReference{};
    unsigned liveFrames{};
    void Queue(const BYTE* data, size_t bytes) {
        if (bytes < size_t(width * height * 4))
            return;
        std::lock_guard<std::mutex> lock(mutex);
        const auto* pixels = reinterpret_cast<const unsigned*>(data);
        latest.assign(pixels, pixels + width * height);
        if (!posted)
            posted = PostMessageW(layer, WM_APP, 0, 0) != FALSE;
    }
    static LRESULT CALLBACK Proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<OverlaySurface*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<OverlaySurface*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (msg == WM_NCHITTEST)
            return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (msg == WM_APP && self) {
            std::lock_guard<std::mutex> lock(self->mutex);
            self->posted = false;
            if (!self->holdReference) {
                self->painted = self->latest;
                ++self->liveFrames;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        if (msg == WM_PAINT && self) {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(window, &ps);
            if (!self->painted.empty())
                SetDIBitsToDevice(dc, 0, 0, self->width, self->height, 0, 0, 0, self->height,
                                  self->painted.data(), &self->bitmap, DIB_RGB_COLORS);
            EndPaint(window, &ps);
            return 0;
        }
        return DefWindowProcW(window, msg, w, l);
    }
    explicit OverlaySurface(HWND parent) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = Proc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"AudVizOverlayFixture";
        RegisterClassW(&cls);
        layer = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, cls.lpszClassName, L"",
                                WS_CHILD | WS_CLIPSIBLINGS, 0, 0, width, height, parent, nullptr,
                                cls.hInstance, this);
        Check(layer != nullptr, "layered child");
    }
    ~OverlaySurface() { DestroyWindow(layer); }
    void Present(BYTE opacity) {
        holdReference = true; // Keep the reference pixel buffer stable only during capture.
        {
            std::lock_guard<std::mutex> lock(mutex);
            painted = latest;
        }
        Check(!painted.empty(), "RGB32 frame available");
        Check(SetLayeredWindowAttributes(layer, 0, opacity, LWA_ALPHA), "uniform window opacity");
        Check(SetWindowPos(layer, HWND_TOP, 0, 0, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE),
              "raise picture layer");
        RedrawWindow(layer, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
};
void OverlayTest(Loaded& loaded) {
    OverlayFixture fixture;
    const int width = fixture.width, height = fixture.height;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    OffscreenOrientationWindow parent(width, height, WS_EX_APPWINDOW);
    // A completely off-monitor rectangle has a zero-size Graphics Capture item.
    // Keep it invisible to the user while DWM composes the test-owned HWND.
    BOOL cloak = TRUE;
    Hr(DwmSetWindowAttribute(parent.value, DWMWA_CLOAK, &cloak, sizeof(cloak)), "cloak test window");
    DWORD cloaked{};
    Hr(DwmGetWindowAttribute(parent.value, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)),
       "confirm test window is invisible");
    Check((cloaked & DWM_CLOAKED_APP) != 0, "application cloak in force before placement");
    Check(SetWindowPos(parent.value, HWND_BOTTOM, 32, 32, width, height, SWP_NOACTIVATE),
          "place invisible compositor target");
    HWND picture =
        CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0,
                        width, height, parent.value, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(picture != nullptr, "source picture child");
    OverlaySurface overlay(parent.value);
    ComPtr<IGraphBuilder> graph;
    Hr(CoCreateInstance(CLSID_FilterGraph, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&graph)),
       "source graph");
    ComPtr<IBaseFilter> source, splitter, renderer;
    Hr(CoCreateInstance(CLSID_AsyncReader, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&source)),
       "file reader");
    ComPtr<IFileSourceFilter> fileSource;
    Hr(source.As(&fileSource), "reader file interface");
    CMediaType avi;
    avi.SetType(&MEDIATYPE_Stream);
    avi.SetSubtype(&MEDIASUBTYPE_Avi);
    Hr(fileSource->Load(fixture.path.c_str(), &avi), "open A/V file");
    Hr(graph->AddFilter(source.Get(), L"AVI source"), "add file reader");
    Hr(CoCreateInstance(CLSID_AviSplitter, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&splitter)),
       "AVI splitter");
    Hr(graph->AddFilter(splitter.Get(), L"AVI splitter"), "add splitter");
    Hr(graph->ConnectDirect(Pin(source.Get(), L"Output").Get(), Pin(splitter.Get(), L"input pin").Get(),
                            nullptr),
       "split A/V file");
    auto viz = loaded.Create();
    Hr(graph->AddFilter(viz.Get(), L"AudViz"), "add visualizer");
    ComPtr<IZPAudVizViewport> viewport;
    Hr(viz.As(&viewport), "viewport");
    Hr(viewport->SetViewportSize(width, height), "picture size");
    auto* audio = new Sink(false);
    ComPtr<IBaseFilter> audioRef = audio;
    // Pace the silent sink like an audio device. An unclocked collector can consume
    // the entire file before the first captured picture, making audio continuity unobservable.
    audio->pin.onAudio = [](IMediaSample* sample) {
        REFERENCE_TIME start{}, end{};
        if (SUCCEEDED(sample->GetTime(&start, &end)) && end > start)
            Sleep(static_cast<DWORD>(std::clamp<LONGLONG>((end - start) / 10000, 1, 250)));
    };
    auto* frames = new Sink(true);
    ComPtr<IBaseFilter> frameRef = frames;
    Hr(graph->AddFilter(audio, L"Silent PCM collector"), "add silent output");
    Hr(graph->AddFilter(frames, L"Overlay samples"), "add RGB32 collector");
    Hr(CoCreateInstance(CLSID_EnhancedVideoRenderer, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&renderer)),
       "source EVR");
    ComPtr<IMFVideoRenderer> init;
    Hr(renderer.As(&init), "EVR initializer");
    Hr(init->InitializeRenderer(nullptr, nullptr), "initialize EVR");
    Hr(graph->AddFilter(renderer.Get(), L"Source picture"), "add source renderer");
    ComPtr<IMFGetService> service;
    ComPtr<IMFVideoDisplayControl> display;
    Hr(renderer.As(&service), "EVR services");
    Hr(service->GetService(MR_VIDEO_RENDER_SERVICE, IID_PPV_ARGS(&display)), "EVR display");
    Hr(display->SetVideoWindow(picture), "offscreen EVR picture");
    RECT rect{0, 0, width, height};
    Hr(display->SetVideoPosition(nullptr, &rect), "EVR rectangle");
    ComPtr<IEnumPins> enumPins;
    Hr(splitter->EnumPins(&enumPins), "splitter streams");
    ComPtr<IPin> pin;
    bool hasAudio = false, hasVideo = false;
    while (enumPins->Next(1, pin.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        PIN_DIRECTION dir{};
        pin->QueryDirection(&dir);
        if (dir != PINDIR_OUTPUT)
            continue;
        ComPtr<IEnumMediaTypes> types;
        Hr(pin->EnumMediaTypes(&types), "source types");
        AM_MEDIA_TYPE* raw{};
        if (types->Next(1, &raw, nullptr) != S_OK)
            continue;
        CMediaType type(*raw);
        DeleteMediaType(raw);
        if (type.majortype == MEDIATYPE_Audio) {
            Hr(graph->ConnectDirect(pin.Get(), Pin(viz.Get(), L"input").Get(), &type),
               "selected audio to AudViz");
            Hr(graph->ConnectDirect(Pin(viz.Get(), L"audio").Get(), &audio->pin, &type),
               "unaltered PCM to sink");
            hasAudio = true;
        } else if (type.majortype == MEDIATYPE_Video) {
            ComPtr<IEnumPins> inputs;
            Hr(renderer->EnumPins(&inputs), "EVR input");
            ComPtr<IPin> input;
            Hr(inputs->Next(1, &input, nullptr), "EVR input pin");
            Hr(graph->Connect(pin.Get(), input.Get()), "source video to EVR");
            hasVideo = true;
        }
    }
    Check(hasAudio && hasVideo, "separate soundtrack and picture");
    Hr(graph->ConnectDirect(Pin(viz.Get(), L"video").Get(), &frames->pin, nullptr),
       "independent visual output");
    CMediaType type;
    Hr(frames->pin.ConnectionMediaType(&type), "RGB layout");
    overlay.bitmap.bmiHeader = type.formattype == FORMAT_VideoInfo2
                                   ? reinterpret_cast<VIDEOINFOHEADER2*>(type.pbFormat)->bmiHeader
                                   : reinterpret_cast<VIDEOINFOHEADER*>(type.pbFormat)->bmiHeader;
    Check(overlay.bitmap.bmiHeader.biWidth == width && abs(overlay.bitmap.bmiHeader.biHeight) == height,
          "fixed test layout");
    frames->pin.onVideo = [&](REFERENCE_TIME, const BYTE* data, size_t bytes) { overlay.Queue(data, bytes); };
    ComPtr<IMediaControl> media;
    Hr(graph.As(&media), "playback control");
    struct Stop {
        IMediaControl* media;
        ~Stop() { media->Stop(); }
    } stop{media.Get()};
    std::cout << "Source video connected to EVR; selected audio and RGB32 connected independently"
              << std::endl;
    Hr(media->Run(), "run source and visualization");
    Wait([&] { return frames->pin.count > 3 && audio->pin.count > 1; }, 6000, "audio and visual samples");
    LONGLONG firstPictureTime{};
    Wait(
        [&] {
            BITMAPINFOHEADER header{sizeof(header)};
            BYTE* data{};
            DWORD bytes{};
            LONGLONG timestamp{};
            const auto hr = display->GetCurrentImage(&header, &data, &bytes, &timestamp);
            unsigned rgb{};
            if (SUCCEEDED(hr) && data && bytes >= width * height * 4 && header.biBitCount == 32)
                memcpy(&rgb, data + (height / 2 * width + width / 2) * 4, 4);
            CoTaskMemFree(data);
            firstPictureTime = timestamp;
            return ((rgb >> 16) & 255) > 135 && ((rgb >> 8) & 255) < 90 && (rgb & 255) > 65;
        },
        6000, "source EVR presented the decoded reference color");
    auto background = CaptureFixtureWindow(parent.value, width, height);
    // A known uniform sample patch ensures a black capture or a hidden EVR cannot pass accidentally.
    const auto center = background[(height / 2) * width + width / 2];
    std::cout << "source center RGB " << std::hex << (center & 0xffffff) << std::dec << std::endl;
    Check(((center >> 16) & 255) > 135 && ((center >> 8) & 255) < 90 && (center & 255) > 65,
          "captured source picture");
    const int initialAudio = audio->pin.count, initialFrames = frames->pin.count;
    for (BYTE alpha : {64, 128, 191, 255}) {
        overlay.Present(alpha);
        size_t matches = 0, dark = 0, total = 0;
        const auto deadline = GetTickCount64() + 4000;
        do {
            Hr(DwmFlush(), "wait for composition");
            const auto composed = CaptureFixtureWindow(parent.value, width, height);
            matches = dark = total = 0;
            for (int y = alpha == 255 ? 0 : 4; y < (alpha == 255 ? height : height - 10); ++y)
                for (int x = alpha == 255 ? 0 : 4; x < (alpha == 255 ? width : width - 4); ++x) {
                    const auto i = y * width + x;
                    const auto row = overlay.bitmap.bmiHeader.biHeight > 0 ? height - 1 - y : y;
                    const auto fg = overlay.painted[row * width + x], bg = background[i];
                    bool match = true;
                    for (int shift : {0, 8, 16}) {
                        const int expected =
                            (((fg >> shift) & 255) * alpha + ((bg >> shift) & 255) * (255 - alpha) + 127) /
                            255;
                        match &= abs(int((composed[i] >> shift) & 255) - expected) <= 3;
                    }
                    ++total;
                    matches += match;
                    dark += match && ((fg & 0xffffff) < 0x303030) && ((fg & 0xff) < 48) &&
                            (((fg >> 8) & 255) < 48);
                }
            if ((alpha == 255 ? matches == total : matches > total * 98 / 100) && dark)
                break;
        } while (GetTickCount64() < deadline);
        std::cout << "alpha " << unsigned(alpha) << " matched " << matches << "/" << total << " dark " << dark
                  << std::endl;
        Check((alpha == 255 ? matches == total : matches > total * 98 / 100) && dark > 0,
              "actual composed pixels including dark areas");
        overlay.holdReference = false;
        const auto previous = overlay.liveFrames;
        Wait([&] { return overlay.liveFrames > previous; }, 2500,
             "presenter consumes subsequent RGB32 frames");
    }
    Check(SendMessageW(overlay.layer, WM_NCHITTEST, 0, 0) == HTTRANSPARENT, "input passes through layer");
    Wait(
        [&] {
            BITMAPINFOHEADER header{sizeof(header)};
            BYTE* data{};
            DWORD bytes{};
            LONGLONG time{};
            const auto hr = display->GetCurrentImage(&header, &data, &bytes, &time);
            CoTaskMemFree(data);
            return SUCCEEDED(hr) && time > firstPictureTime && audio->pin.count > initialAudio &&
                   frames->pin.count > initialFrames;
        },
        5000, "source picture, selected audio and visualization advance through opacity changes");
    Hr(media->Stop(), "stop A/V graph");
    Check(!audio->pin.observations.empty(), "selected PCM received");
    const auto& bytes = audio->pin.observations.front().bytes;
    Check(bytes.size() >= 64, "original PCM length");
    for (unsigned i = 0; i < 32; ++i) {
        short sample{};
        memcpy(&sample, bytes.data() + 2 * i, 2);
        Check(sample == short((i % 32) * 127), "original PCM content");
    }
}
