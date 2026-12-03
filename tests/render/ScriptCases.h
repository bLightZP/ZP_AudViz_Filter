// Run by Test-ExternalEffects.ps1 in its own executable and effects directory.
void ScriptTest(const std::filesystem::path& dir, bool green, const std::wstring& heldKey) {
    constexpr unsigned w = 321, h = 181;
    Check(effects::Count() == 1 && effects::At(0)->id == 1, "standalone filter has only ribbon");
    GpuScene gpu;
    Hr(gpu.Initialize(w, h, 731, {}, true), "script GPU");
    HANDLE gate = nullptr;
    if (!heldKey.empty())
        gate = CreateMutexW(nullptr, TRUE, (L"Local\\ZPAudViz-FX-" + heldKey).c_str());
    auto root = dir / L"VizEffects";
    std::filesystem::copy_file(dir / L"sample.txt", root / L"Example.hlsl");
    effects::DiscoverScripts();
    Check(effects::Count() == 2 && effects::At(1)->id == 20001, "discover script after initialization");
    effects::State state;
    auto request = SelectPilot(state, 20001);
    Hr(gpu.RequestEffect(request, &state), "request external effect");
    bool observed = false, activated = false;
    const auto end = GetTickCount64() + 15000;
    for (unsigned n = 0; GetTickCount64() < end; ++n) {
        auto t = FrameTime(n, 30, 1);
        auto hr = gpu.Submit(t, t + 333333, 1, true, {}, 0, true);
        Hr(hr, "submit during compilation");
        if (hr == S_OK) {
            auto pixels = Read(gpu, w, h);
            auto channel = [&](unsigned x, unsigned y, unsigned c) { return pixels[4 * (y * w + x) + c]; };
            if (gpu.EffectStatus().preparing) {
                Check(gpu.EffectStatus().activeId == 0, "placeholder reports pending script");
                unsigned xMin = w, xMax = 0, yMin = h, yMax = 0;
                for (unsigned y = 0; y < h; ++y)
                    for (unsigned x = 0; x < w; ++x)
                        if (channel(x, y, 0)) {
                            xMin = std::min(x, xMin);
                            xMax = std::max(x, xMax);
                            yMin = std::min(y, yMin);
                            yMax = std::max(y, yMax);
                            Check(channel(x, y, 0) == 238 && channel(x, y, 1) == 238 &&
                                      channel(x, y, 2) == 238,
                                  "white glyphs");
                        }
                Check(xMin + xMax == w - 1 && std::abs(int(yMin + yMax) - int(h - 1)) <= 1, "text centered");
                for (unsigned x : {62u, 74u, 86u})
                    Check(channel(xMin + x, yMin + 6, 0) == 238, "three separated dots");
                if (gate)
                    Check(gpu.Submit(t, t + 333333, 1, true, {}, 0, true) == S_FALSE,
                          "paused compilation consumes only one preroll slot");
                observed = true;
                if (gate) {
                    ReleaseMutex(gate);
                    CloseHandle(gate);
                    gate = nullptr;
                }
            } else {
                Check(gpu.EffectStatus().activeId == 20001, "actual external effect active");
                Check(channel(0, 0, green ? 1 : 2) == 255 && channel(w - 1, h - 1, green ? 2 : 1) == 0,
                      "expected script output");
                activated = true;
                break;
            }
        }
        Sleep(2);
    }
    Check(activated && (heldKey.empty() || observed), "cold placeholder replaced automatically");
    std::ofstream(root / L"Invalid.hlsl") << "// @effect 20002 | Broken\nthis is invalid HLSL\n";
    std::ofstream(root / L"Duplicate.hlsl") << "// @effect 20001 | Duplicate\n";
    effects::DiscoverScripts();
    Check(effects::Count() == 3 && effects::At(1)->id == 20001,
          "append without renumbering, ignore duplicate");
    auto invalid = SelectPilot(state, 20002);
    Hr(gpu.RequestEffect(invalid, &state), "request broken shader");
    const auto deadline = GetTickCount64() + 5000;
    while (GetTickCount64() < deadline && gpu.EffectStatus().serial != invalid.serial) {
        auto hr = gpu.Submit(0, 333333, 1, true, {});
        Hr(hr, "failed compile keeps GPU delivery alive");
        if (hr == S_OK)
            Read(gpu, w, h);
        Sleep(1);
    }
    Check(!gpu.EffectStatus().preparing && FAILED(gpu.EffectStatus().result) &&
              gpu.EffectStatus().activeId == 20001,
          "failed compile restores healthy effect");
    Hr(gpu.ValidateDeviceMessages(), "script D3D validation");
}
