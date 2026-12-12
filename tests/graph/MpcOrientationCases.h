#pragma once

// Test-only declaration of the renderer's published configuration ABI.
struct __declspec(uuid("37CBDF10-D65E-4E5A-8F37-40E0C8EA1695")) MpcInspection : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetBool(LPCSTR, bool*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetInt(LPCSTR, int*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetInt64(LPCSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDouble(LPCSTR, double*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetString(LPCSTR, LPWSTR*, unsigned*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetBin(LPCSTR, void**, unsigned*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBool(LPCSTR, bool) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetInt(LPCSTR, int) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetInt64(LPCSTR, INT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDouble(LPCSTR, double) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetString(LPCSTR, LPWSTR, int) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBin(LPCSTR, void*, int) = 0;
};

struct MpcTestProfile {
    HKEY key = nullptr;
    std::wstring name;
    explicit MpcTestProfile(unsigned mode) {
        name = L"Software\\ZPAudVizOrientationTest-" + std::to_wstring(GetCurrentProcessId());
        DWORD disposition = 0;
        Hr(HRESULT_FROM_WIN32(RegCreateKeyExW(HKEY_CURRENT_USER, name.c_str(), 0, nullptr,
              REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key, &disposition)), "private renderer profile");
        HKEY preference = nullptr;
        Hr(HRESULT_FROM_WIN32(RegCreateKeyExW(key, L"Software\\Inmatrix\\ZPAudViz", 0, nullptr,
              REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &preference, nullptr)), "private effect preference");
        RegCloseKey(preference);
        HKEY settings = nullptr;
        Hr(HRESULT_FROM_WIN32(RegCreateKeyExW(key, L"Software\\MPC-BE Filters\\MPC Video Renderer", 0,
              nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &settings, &disposition)), "private renderer settings");
        const DWORD enabled = mode == 11;
        const auto set = RegSetValueExW(settings, L"UseD3D11", 0, REG_DWORD,
                                      reinterpret_cast<const BYTE*>(&enabled), sizeof(enabled));
        RegCloseKey(settings);
        Hr(HRESULT_FROM_WIN32(set), "private renderer mode");
        Hr(HRESULT_FROM_WIN32(RegOverridePredefKey(HKEY_CURRENT_USER, key)), "process-only renderer profile");
    }
    ~MpcTestProfile() {
        RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
        if (key) RegCloseKey(key);
        RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str());
    }
};
struct OffscreenOrientationWindow {
    HWND value = nullptr;
    OffscreenOrientationWindow(int width, int height, DWORD extraStyle = WS_EX_TOOLWINDOW) {
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 4096;
        value = CreateWindowExW(WS_EX_NOACTIVATE | extraStyle, L"STATIC", L"AudViz isolated orientation",
                               WS_POPUP, x, 0, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Check(value != nullptr, "offscreen orientation window");
        ShowWindow(value, SW_SHOWNOACTIVATE);
    }
    ~OffscreenOrientationWindow() { if (value) DestroyWindow(value); }
};

bool CaptureMpcOrientation(MpcInspection* inspect, const std::filesystem::path& destination, bool ribbon) {
    for (unsigned i = 0; i < 4; ++i) Hr(inspect->SetBool("cmd_redraw", true), "offscreen redraw");
    void* dib = nullptr;
    unsigned bytes = 0;
    Hr(inspect->GetBin("displayedImage", &dib, &bytes), "offscreen displayed-image readback");
    std::unique_ptr<void, decltype(&LocalFree)> owner(dib, &LocalFree);
    Check(dib && bytes > sizeof(BITMAPINFOHEADER), "displayed bitmap present");
    const auto* info = static_cast<const BITMAPINFOHEADER*>(dib);
    Check(info->biSize == sizeof(*info) && info->biBitCount == 32 && info->biWidth > 0,
          "displayed bitmap layout");
    const unsigned stride = info->biWidth * 4;
    const unsigned height = std::abs(info->biHeight);
    Check(bytes >= sizeof(*info) + stride * height, "displayed bitmap length");
    BITMAPFILEHEADER file{};
    file.bfType = 0x4d42;
    file.bfSize = sizeof(file) + bytes;
    file.bfOffBits = sizeof(file) + sizeof(*info);
    std::ofstream stream(destination, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(&file), sizeof(file));
    stream.write(static_cast<const char*>(dib), bytes);
    Check(stream.good(), "save offscreen orientation evidence");
    const auto* data = static_cast<const BYTE*>(dib) + sizeof(*info);
    const auto* top = data + (info->biHeight > 0 ? height - 1 : 0) * stride;
    const auto* bottom = data + (info->biHeight > 0 ? 0 : height - 1) * stride;
    std::cout << "capture=" << destination.filename().string() << " topBlue=" << unsigned(top[0])
              << " bottomBlue=" << unsigned(bottom[(info->biWidth - 1) * 4]) << "\n";
    return !ribbon || bottom[(info->biWidth - 1) * 4] > top[0] + 2;
}

enum class MpcCheck { Orientation, ProjectM, CpuSize, Viewport, ProjectMViewport, ScriptViewport, Adaptive };
void MpcOrientationTest(Loaded& loaded, unsigned mode, const std::filesystem::path& evidence,
                        MpcCheck check = MpcCheck::Orientation) {
    Check(mode == 9 || mode == 11, "renderer mode 9 or 11");
    if (check == MpcCheck::Orientation) std::filesystem::create_directories(evidence);
    MpcTestProfile profile(mode);
    OffscreenOrientationWindow window(320, 180);
    const bool cpuSize = check == MpcCheck::CpuSize;
    Graph g(loaded, false, false, false, false, cpuSize ? 1280 : 320, cpuSize ? 720 : 180);
    const bool resize = check == MpcCheck::Adaptive || check == MpcCheck::Viewport || check == MpcCheck::ProjectMViewport || check == MpcCheck::ScriptViewport;
    ComPtr<IZPAudVizViewport> viewport;
    if (resize) {
        Hr(g.filter.As(&viewport), "viewport interface");
        Hr(viewport->SetViewportSize(320, 180), "initial physical viewport");
    }
    g.audio->pin.collect = false; // Collector only; the graph has no audio renderer/device.
    ComPtr<IBaseFilter> renderer;
    const GUID clsid = {0x71f080aa, 0x8661, 0x4093, {0xb1,0x5e,0x4f,0x69,0x03,0xe7,0x7d,0x0a}};
    Hr(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&renderer)), "installed MPC-VR");
    ComPtr<MpcInspection> inspection;
    Hr(renderer.As(&inspection), "MPC-VR inspection ABI");
    ComPtr<IVideoWindow> videoWindow;
    Hr(renderer.As(&videoWindow), "MPC-VR video window");
    const auto autoShow = videoWindow->put_AutoShow(OAFALSE);
    if (autoShow != E_NOTIMPL) Hr(autoShow, "disable automatic renderer show");
    Hr(videoWindow->put_Owner(reinterpret_cast<OAHWND>(window.value)), "offscreen renderer owner");
    const auto style = videoWindow->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS);
    if (style != E_NOTIMPL) Hr(style, "renderer child style");
    Hr(videoWindow->SetWindowPosition(0, 0, 320, 180), "offscreen renderer rectangle");
    const auto visible = videoWindow->put_Visible(OATRUE);
    if (visible != E_NOTIMPL) Hr(visible, "offscreen renderer child visible");
    Hr(g.graph->AddFilter(renderer.Get(), L"isolated MPC-VR"), "add installed renderer");
    ComPtr<IEnumPins> pins;
    Hr(renderer->EnumPins(&pins), "MPC input enumeration");
    ComPtr<IPin> input;
    for (;;) {
        ComPtr<IPin> pin;
        if (pins->Next(1, &pin, nullptr) != S_OK) break;
        PIN_DIRECTION direction{};
        Hr(pin->QueryDirection(&direction), "MPC pin direction");
        if (direction == PINDIR_INPUT) { input = pin; break; }
    }
    Check(input != nullptr, "MPC input pin");
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), input.Get(), nullptr), "direct RGB32 to installed MPC-VR");
    ComPtr<IBasicVideo> basicVideo;
    Hr(renderer.As(&basicVideo), "MPC-VR basic video");
    Hr(basicVideo->SetDestinationPosition(0, 0, 320, 180), "offscreen image destination");
    int actualMode = 0;
    Hr(inspection->GetInt("renderType", &actualMode), "actual MPC render mode");
    Check(actualMode == static_cast<int>(mode), "isolated MPC render mode selected");
    INT64 version = 0;
    Hr(inspection->GetInt64("version", &version), "installed MPC version");
    std::cout << "MPC mode=" << actualMode << " version=" << version << " bits=" << sizeof(void*) * 8 << "\n";
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "orientation effect control");
    if (resize) {
        const auto effectId = check == MpcCheck::ProjectMViewport ? 0xd04d0001u :
                              check == MpcCheck::ScriptViewport ? 1114u : ZP_EFFECT_RIBBON;
        if (effectId != ZP_EFFECT_RIBBON) {
            ZPEffectSelection selection{sizeof(selection), 1, effectId, ZP_EFFECT_BALANCED, 0,
                                        ZP_EFFECT_SEED_EXPLICIT, {}, 731, ZP_EFFECT_ANY_REVISION};
            uint64_t serial{};
            Hr(effects->SelectEffect(&selection, &serial), "select feedback effect before drag");
        }
        Hr(g.media->Run(), "start resize playback once");
        Wait([&] { return Status(g.control.Get()).delivered >= 6; }, 8000, "playback before drag");
        Wait([&] { return EffectStatus(effects.Get()).activeId == effectId; }, 8000, "active resize effect");
        if (check == MpcCheck::Adaptive) {
            return AdaptiveRenderer(g, window.value, [&](unsigned width, unsigned height) {
                long w = 0, h = 0;
                if (FAILED(basicVideo->GetVideoSize(&w, &h)) || unsigned(w) != width || unsigned(h) != height)
                    return false;
                void* dib = nullptr;
                unsigned bytes = 0;
                Hr(inspection->GetBin("displayedImage", &dib, &bytes), "adaptive renderer image");
                std::unique_ptr<void, decltype(&LocalFree)> owner(dib, &LocalFree);
                auto* pixels = static_cast<BYTE*>(dib);
                unsigned lit = 0;
                for (size_t i = sizeof(BITMAPINFOHEADER); pixels && i + 3 < bytes; i += 4)
                    if (std::max({pixels[i], pixels[i + 1], pixels[i + 2]}) > 32) ++lit;
                Check(lit > 100 && EffectStatus(effects.Get()).activeId == effectId, "active image across resize");
                return true;
            });
        }
        const auto active = effectId;
        int tone = 0;
        auto move = [&](int w, int h) {
            Check(SetWindowPos(window.value, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE), "resize offscreen owner");
            Hr(videoWindow->SetWindowPosition(0, 0, w, h), "resize renderer child");
            Hr(basicVideo->SetDestinationPosition(0, 0, w, h), "resize displayed picture");
            Hr(viewport->SetViewportSize(w, h), "post physical picture size");
        };
        const auto before = Status(g.control.Get());
        for (int i = 1; i <= 20; ++i) {
            int w = 320 + 8 * i, h = 180 + 4 * i;
            move(w, h);
            g.SendTone(tone++);
            const auto until = GetTickCount64() + 14;
            Wait([&] { return GetTickCount64() >= until; }, 1000, "drag and pump");
            Check(Status(g.control.Get()).width == 320, "no intermediate resize");
        }
        Check(Status(g.control.Get()).delivered > before.delivered + 2, "animation continued during drag");
        for (auto [w, h] : {std::pair{480, 260}, std::pair{1920, 1080}, std::pair{221, 337}, std::pair{320, 180}}) {
            move(w, h);
            const auto until = GetTickCount64() + 5000;
            auto matches = [&] {
                long rw = 0, rh = 0;
                auto st = Status(g.control.Get());
                return st.width == unsigned(w) && st.height == unsigned(h) &&
                       SUCCEEDED(basicVideo->GetVideoSize(&rw, &rh)) && rw == w && rh == h;
            };
            while (!matches() && GetTickCount64() < until) {
                g.SendTone(tone++);
                const auto next = GetTickCount64() + 10;
                Wait([&] { return GetTickCount64() >= next; }, 500, "muted resize playback");
            }
            auto st = Status(g.control.Get());
            if (!matches()) std::cerr << "target " << w << "x" << h << ", wire " << st.width << "x" << st.height
                                      << ", flags " << st.flags << ", hr " << std::hex << st.lastVideoResult << "\n";
            Check(matches(), "filter and installed renderer adopted settled size");
            const auto frames = st.delivered;
            Wait([&] { return Status(g.control.Get()).delivered >= frames + 5; }, 4000, "frames after live format change");
            Check(EffectStatus(effects.Get()).activeId == active && st.state == 2 &&
                  !(st.flags & (ZP_STATUS_RECONNECT_REQUIRED | ZP_STATUS_VIDEO_SUSPENDED)), "effect and graph stay active");
            void* dib = nullptr;
            unsigned bytes = 0;
            Hr(inspection->GetBin("displayedImage", &dib, &bytes), "read resized renderer output");
            std::unique_ptr<void, decltype(&LocalFree)> owner(dib, &LocalFree);
            auto* pixels = static_cast<BYTE*>(dib);
            unsigned lit = 0;
            for (size_t i = sizeof(BITMAPINFOHEADER); pixels && i + 3 < bytes; i += 4)
                if (std::max({pixels[i], pixels[i+1], pixels[i+2]}) > 32) ++lit;
            Check(lit > 100, "resized display contains the visualization");
        }
        Check(Status(g.control.Get()).audioSamples == unsigned(tone) && GetForegroundWindow() != window.value &&
              !IsChild(window.value, GetForegroundWindow()), "all PCM passed through, offscreen window never active");
        std::cout << "Continuous drag, grow, portrait and restore passed; " << tone << " silent audio samples\n";
        return;
    }
    if (cpuSize) {
        ComPtr<IZPAudVizTestControl> fault;
        Hr(g.filter.As(&fault), "MPC CPU fault interface");
        Hr(g.media->Run(), "MPC GPU playback");
        Wait([&] { return Status(g.control.Get()).delivered > 1; }, 6000, "MPC GPU samples");
        Hr(fault->InjectFault(1), "MPC live switch to CPU");
        Wait([&] {
            const auto status = Status(g.control.Get());
            return (status.flags & ZP_STATUS_RECONNECT_REQUIRED) || (status.renderMode == 2 && status.width == 640);
        }, 6000, "MPC handles native CPU format");
        if (Status(g.control.Get()).flags & ZP_STATUS_RECONNECT_REQUIRED) {
            Hr(g.media->Stop(), "stop for MPC reconnect");
            Hr(g.graph->Disconnect(g.videoPin.Get()), "disconnect MPC output");
            Hr(g.graph->Disconnect(input.Get()), "disconnect MPC input");
            Hr(g.graph->ConnectDirect(g.videoPin.Get(), input.Get(), nullptr), "negotiate native CPU with MPC");
            Hr(g.media->Run(), "MPC native CPU playback");
            std::cout << "MPC required video reconnection\n";
        }
        Wait([&] {
            long w = 0, h = 0;
            return Status(g.control.Get()).renderMode == 2 && SUCCEEDED(basicVideo->GetVideoSize(&w, &h)) && w == 640 && h == 360;
        }, 6000, "MPC reports native 640x360 input");
        return;
    }
    if (check == MpcCheck::ProjectM) {
        ZPEffectSelection selection{sizeof(selection), 1, 0xd04d0001u, ZP_EFFECT_BALANCED, 0,
                                    ZP_EFFECT_SEED_EXPLICIT, {}, 731, ZP_EFFECT_ANY_REVISION};
        std::uint64_t serial = 0;
        Hr(effects->SelectEffect(&selection, &serial), "MPC projectM select");
        Hr(g.media->Run(), "MPC projectM run");
        Wait([&] { return EffectStatus(effects.Get()).completedSerial == serial; }, 8000, "MPC projectM ready");
        Check(EffectStatus(effects.Get()).activeId == selection.effectId, "MPC projectM active");
        for (int i = 0; i < 65; ++i) {
            g.SendTone(i);
            Wait([until = GetTickCount64() + 10] { return GetTickCount64() >= until; }, 500, "muted MPC PCM");
        }
        Hr(g.media->Pause(), "MPC projectM pause");
        Hr(inspection->SetBool("cmd_redraw", true), "MPC projectM redraw");
        void* dib = nullptr;
        unsigned bytes = 0;
        Hr(inspection->GetBin("displayedImage", &dib, &bytes), "MPC projectM displayed image");
        std::unique_ptr<void, decltype(&LocalFree)> owner(dib, &LocalFree);
        Check(dib && bytes > sizeof(BITMAPINFOHEADER), "MPC projectM bitmap");
        auto header = static_cast<const BITMAPINFOHEADER*>(dib);
        Check(header->biSize == sizeof(*header) && header->biBitCount == 32, "MPC projectM pixel format");
        unsigned lit = 0;
        for (size_t i = sizeof(*header); i + 3 < bytes; i += 4) {
            const auto* p = static_cast<const BYTE*>(dib) + i;
            if (std::max({p[0],p[1],p[2]}) > 72) ++lit;
        }
        Check(lit > 300 && !IsChild(window.value, GetForegroundWindow()) &&
              GetForegroundWindow() != window.value, "offscreen MPC displays projectM and never owns foreground");
        Hr(g.media->Stop(), "MPC projectM stop");
        std::cout << "projectM displayed image: " << lit << " lit pixels, audio collector only\n";
        return;
    }
    auto capture = [&](const wchar_t* name, bool ribbon) {
        Hr(g.media->Pause(), "freeze orientation capture");
        const auto start = GetTickCount64();
        Wait([&] { return GetTickCount64() - start >= 150; }, 1000, "settle paused renderer");
        Check(!IsChild(window.value, GetForegroundWindow()) && GetForegroundWindow() != window.value,
              "orientation harness never owns foreground");
        return CaptureMpcOrientation(inspection.Get(), evidence / name, ribbon);
    };
    auto playFrames = [&] {
        const auto before = Status(g.control.Get()).delivered;
        Hr(g.media->Run(), "orientation renderer Run");
        Wait([&] { return Status(g.control.Get()).delivered >= before + 6; }, 6000, "MPC displays frames");
    };
    playFrames();
    Check(capture(L"01-ribbon-initial.bmp", true), "initial MPC image upright");
    CMediaType negotiated;
    Hr(input->ConnectionMediaType(&negotiated), "MPC accepted type");
    const auto* bitmap = negotiated.formattype == FORMAT_VideoInfo2
        ? &reinterpret_cast<VIDEOINFOHEADER2*>(negotiated.pbFormat)->bmiHeader
        : &reinterpret_cast<VIDEOINFOHEADER*>(negotiated.pbFormat)->bmiHeader;
    std::cout << "MPC accepted biHeight=" << bitmap->biHeight << " width=" << bitmap->biWidth << "\n";
    unsigned index = 2;
    for (std::uint32_t id : {1063u, 1005u, 1u, 1063u}) {
        ZPEffectSelection selection{sizeof(selection), 1, id, ZP_EFFECT_BALANCED, 250,
                                   ZP_EFFECT_SEED_EXPLICIT, {}, 123, ZP_EFFECT_ANY_REVISION};
        std::uint64_t serial = 0;
        Hr(effects->SelectEffect(&selection, &serial), "MPC cycle effect");
        Hr(g.media->Run(), "MPC cycle Run");
        Wait([&] { const auto s = EffectStatus(effects.Get());
                   return s.completedSerial == serial && s.transitionMode == 0; }, 6000, "MPC cycle applied");
        playFrames();
        const auto name = std::to_wstring(index++) + L"-effect-" + std::to_wstring(id) + L".bmp";
        Check(capture(name.c_str(), id == 1), "MPC image remains upright after cycle");
    }
    // This is the boundary the scene-buffer-only tests never exercised.
    Hr(g.source->pin.DeliverBeginFlush(), "MPC seek BeginFlush");
    Hr(g.source->pin.DeliverEndFlush(), "MPC seek EndFlush");
    Hr(g.source->pin.DeliverNewSegment(10000000, 100000000, 1), "MPC seek NewSegment");
    ZPEffectSelection ribbon{sizeof(ribbon), 1, 1, ZP_EFFECT_BALANCED, 0,
                            ZP_EFFECT_SEED_EXPLICIT, {}, 123, ZP_EFFECT_ANY_REVISION};
    std::uint64_t serial = 0;
    Hr(effects->SelectEffect(&ribbon, &serial), "MPC post-seek ribbon");
    playFrames();
    const bool upright = capture(L"06-ribbon-after-seek.bmp", true);
    Hr(g.media->Stop(), "MPC orientation Stop");
    playFrames();
    const bool restartedUpright = capture(L"07-ribbon-after-restart.bmp", true);
    Hr(g.media->Stop(), "MPC orientation final Stop");
    Check(upright, "MPC image remains upright after seek and cycle");
    Check(restartedUpright, "MPC image remains upright after Stop/Run");
}
