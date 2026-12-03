#include "render/GpuScene.h"
#include "effects/ProjectMPaths.h"
#include "effects/Scripts.h"
#include "render/CpuScene.h"
#include "render/Timeline.h"
#include "OfflineAudio.h"
#include "effects/Conditioning.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace {
using namespace zp;
void Check(bool value, const char* label) {
    if (!value)
        throw std::runtime_error(label);
}
void Hr(HRESULT hr, const char* label) {
    if (FAILED(hr)) {
        char text[200];
        sprintf_s(text, "%s: 0x%08lx", label, hr);
        throw std::runtime_error(text);
    }
}
using Pixels = std::vector<BYTE>;
void CheckImage(const Pixels& pixels, unsigned width, unsigned height, unsigned stride,
                bool bottomUp = false) {
    const auto top = bottomUp ? (height - 1) * stride : 0;
    const auto bottom = bottomUp ? (width - 1) * 4 : (height - 1) * stride + (width - 1) * 4;
    Check(pixels[top] > pixels[top + 2] && pixels[bottom] > pixels[bottom + 2], "BGR scene corners");
    Check(pixels[bottom] > pixels[top] + 2, "scene orientation gradient");
    unsigned lit = 0, white = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const auto* p = pixels.data() + static_cast<std::size_t>(y) * stride + x * 4;
            Check(p[3] == 255, "opaque unused byte");
            if (std::max({p[0], p[1], p[2]}) > 100)
                ++lit;
            if (p[0] > 245 && p[1] > 245 && p[2] > 245)
                ++white;
        }
        for (unsigned x = width * 4; x < stride; ++x)
            Check(pixels[static_cast<std::size_t>(y) * stride + x] == 0, "zero padding");
    }
    Check(lit > width * height / 1000, "visible composition");
    Check(white < width * height / 50, "bounded highlights");
}
Pixels Read(GpuScene& gpu, unsigned width, unsigned height, bool cooperative = false) {
    const auto deadline = GetTickCount64() + 4000;
    while (GetTickCount64() < deadline) {
        GpuScene::ReadyFrame frame{};
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto hr = gpu.TryRead(frame, mapped);
        Hr(hr, "GPU map");
        if (hr == S_OK) {
            Check(mapped.RowPitch >= width * 4, "GPU row pitch");
            Pixels pixels(static_cast<std::size_t>(width) * height * 4);
            for (unsigned y = 0; y < height; ++y)
                std::memcpy(pixels.data() + static_cast<std::size_t>(y) * width * 4,
                            static_cast<const BYTE*>(mapped.pData) +
                                static_cast<std::size_t>(y) * mapped.RowPitch,
                            width * 4);
            gpu.Unmap(frame.slot);
            return pixels;
        }
        if (cooperative) SwitchToThread();
        else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("GPU correctness readback watchdog");
}
void WritePng(const std::filesystem::path& path, const Pixels& pixels, unsigned width, unsigned height) {
    ComPtr<IWICImagingFactory> factory;
    Hr(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)),
       "WIC factory");
    ComPtr<IWICStream> stream;
    Hr(factory->CreateStream(&stream), "WIC stream");
    Hr(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "PNG path");
    ComPtr<IWICBitmapEncoder> encoder;
    Hr(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
    Hr(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG initialize");
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    Hr(encoder->CreateNewFrame(&frame, &options), "PNG frame");
    Hr(frame->Initialize(options.Get()), "PNG frame initialize");
    Hr(frame->SetSize(width, height), "PNG dimensions");
    auto format = GUID_WICPixelFormat32bppBGRA;
    Hr(frame->SetPixelFormat(&format), "PNG layout");
    Check(format == GUID_WICPixelFormat32bppBGRA, "PNG BGRA support");
    Hr(frame->WritePixels(height, width * 4, static_cast<UINT>(pixels.size()),
                          const_cast<BYTE*>(pixels.data())),
       "PNG pixels");
    Hr(frame->Commit(), "PNG frame commit");
    Hr(encoder->Commit(), "PNG commit");
}
void CpuTest() {
    auto config = ZPAudVizDefaultConfiguration();
    config.width = 311;
    config.height = 197;
    config.viewportWidth = 96;
    config.viewportHeight = 64;
    config.seed = 123;
    auto first = std::make_unique<CpuScene>(), second = std::make_unique<CpuScene>();
    Hr(first->Initialize(config), "CPU initialize");
    Hr(second->Initialize(config), "CPU replay initialize");
    const auto size = first->Size();
    Check(size.width == 96 && size.height == 60, "native CPU raster fits viewport");
    const auto stride = size.width * 4 + 16;
    Pixels a(static_cast<std::size_t>(stride) * size.height + 64, 0xcd), b(a.size(), 0xcd);
    for (unsigned i = 0; i < 8; ++i) {
        const auto time = FrameTime(i, 15, 1);
        const auto f = analysis::Synthetic(time, 123);
        first->Render(time, a.data() + 32, stride, false, f, 1);
        second->Render(time, b.data() + 32, stride, false, f, 1);
        Check(a == b, "CPU deterministic replay");
    }
    for (unsigned i = 0; i < 32; ++i)
        Check(a[i] == 0xcd && a[a.size() - 1 - i] == 0xcd, "CPU destination guards");
    Pixels image(a.begin() + 32, a.end() - 32);
    CheckImage(image, size.width, size.height, stride);
    const auto time = FrameTime(4, 15, 1);
    const auto f = analysis::Synthetic(time, 123);
    first->Render(time, a.data() + 32, stride, false, f, 2);
    Hr(second->Initialize(config), "CPU reset initialize");
    second->Render(time, b.data() + 32, stride, false, f, 2);
    Check(a == b, "CPU generation reset removes history");
    second->Render(time, b.data() + 32, stride, true, f, 3);
    for (unsigned y = 0; y < size.height; ++y)
        Check(std::memcmp(a.data() + 32 + static_cast<std::size_t>(y) * stride,
                          b.data() + 32 + static_cast<std::size_t>(size.height - 1 - y) * stride,
                          size.width * 4) == 0,
              "CPU orientation");
    config.width = 0;
    Check(first->Initialize(config) == E_INVALIDARG, "invalid CPU dimensions");
    const auto saved = a;
    first->Render(time, a.data() + 32, stride, false, f, 2);
    Check(a == saved, "failed CPU initialization disables rendering");
    analysis::Features invalid;
    invalid.bass = std::numeric_limits<float>::quiet_NaN();
    invalid.peak = std::numeric_limits<float>::infinity();
    invalid.left.fill(invalid.bass);
    effects::MusicResponse music;
    const auto sanitized = MakeSceneFrame(160, 90, 80, 45, INT64_MAX, 0.016f, UINT64_MAX, invalid, {}, music, true);
    for (const auto value : sanitized.levels)
        Check(std::isfinite(value), "safe scene controls");
    for (const auto& row : sanitized.waveform)
        for (const auto value : row)
            Check(std::isfinite(value), "safe waveform controls");
    for (const auto dimensions : {std::pair{127u, 311u}, std::pair{509u, 111u}, std::pair{1u, 1u}}) {
        config.width = dimensions.first;
        config.height = dimensions.second;
        config.viewportWidth = 96;
        config.viewportHeight = 96;
        Hr(first->Initialize(config), "CPU aspect initialize");
        const auto raster = first->Size();
        Pixels pixels(static_cast<std::size_t>(raster.width) * raster.height * 4);
        first->Render(10000000, pixels.data(), raster.width * 4, false, analysis::Synthetic(10000000, 1), 1);
        if (raster.width > 1)
            CheckImage(pixels, raster.width, raster.height, raster.width * 4);
        else
            Check(pixels[3] == 255, "single-pixel fallback");
    }
    config.width = config.viewportWidth = 160;
    config.height = config.viewportHeight = 90;
    config.seed = 1;
    Hr(first->Initialize(config), "CPU seed initialize");
    config.seed = 2;
    Hr(second->Initialize(config), "CPU other seed initialize");
    Pixels x(160 * 90 * 4), y(x.size());
    const auto synthetic = analysis::Synthetic(10000000, 1);
    first->Render(10000000, x.data(), 640, false, synthetic, 1);
    second->Render(10000000, y.data(), 640, false, synthetic, 1);
    Check(x != y, "seed varies composition");
    config.seed = 1;
    Hr(second->Initialize(config, {0.2f, 0.8f}), "CPU tuning initialize");
    second->Render(10000000, y.data(), 640, false, synthetic, 1);
    Check(x != y, "development palette/energy controls");
    // A backward clock jump must erase old flow even without a new generation.
    first->Render(9000000, x.data(), 640, false, synthetic, 1);
    Hr(second->Initialize(config), "CPU seek reference initialize");
    second->Render(9000000, y.data(), 640, false, synthetic, 1);
    Check(x == y, "CPU backward-time reset");
    // Equal presentation spans at different frame cadences should retain the
    // same composition; flow must not decay once-per-frame at the borders.
    Hr(first->Initialize(config), "CPU cadence initialize");
    Hr(second->Initialize(config), "CPU cadence reference initialize");
    for (unsigned i = 0; i <= 30; ++i) {
        const auto t = FrameTime(i, 30, 1);
        first->Render(t, x.data(), 640, false, analysis::Synthetic(t, 1), 1);
        if (i % 2 == 0)
            second->Render(t, y.data(), 640, false, analysis::Synthetic(t, 1), 1);
    }
    double difference = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        difference += std::abs(static_cast<int>(x[i]) - y[i]);
    Check(difference / x.size() < 6, "time-based flow across frame cadences");
}
void GpuTest() {
    auto gpu = std::make_unique<GpuScene>();
    Hr(gpu->Initialize(160, 90, 123), "GPU initialize");
    Pixels a;
    for (unsigned i = 0; i < 8; ++i) {
        const auto t = FrameTime(i, 30, 1);
        Hr(gpu->Submit(t, FrameTime(i + 1, 30, 1), 1, true, analysis::Synthetic(t, 123)), "GPU submit");
        a = Read(*gpu, 160, 90);
    }
    CheckImage(a, 160, 90, 640);
    const auto t = FrameTime(4, 30, 1);
    Hr(gpu->Submit(t, FrameTime(5, 30, 1), 2, true, analysis::Synthetic(t, 123)), "GPU reset submit");
    a = Read(*gpu, 160, 90);
    auto replay = std::make_unique<GpuScene>();
    Hr(replay->Initialize(160, 90, 123), "GPU replay initialize");
    Hr(replay->Submit(t, FrameTime(5, 30, 1), 2, true, analysis::Synthetic(t, 123)), "GPU replay submit");
    const auto b = Read(*replay, 160, 90);
    Check(a == b, "GPU generation reset and deterministic replay");
    Hr(gpu->Submit(0, 333333, 2, true, analysis::Synthetic(0, 123)), "GPU backward submit");
    a = Read(*gpu, 160, 90);
    Hr(replay->Initialize(160, 90, 123), "GPU seek reference initialize");
    Hr(replay->Submit(0, 333333, 2, true, analysis::Synthetic(0, 123)), "GPU seek reference submit");
    Check(a == Read(*replay, 160, 90), "GPU backward-time reset");
    Hr(gpu->Initialize(90, 160, 123), "GPU portrait initialize");
    Hr(gpu->Submit(0, 333333, 1, true, analysis::Synthetic(0, 123)), "GPU portrait submit");
    CheckImage(Read(*gpu, 90, 160), 90, 160, 360);
    for (unsigned i = 0; i < 3; ++i)
        Hr(gpu->Submit(i * 333333, (i + 1) * 333333, 1, true, analysis::Synthetic(0, 123)),
           "GPU ring submit");
    Check(gpu->Submit(1000000, 1333333, 1, true, analysis::Synthetic(0, 123)) == S_FALSE,
          "bounded staging ring");
    Check(gpu->Initialize(0, 90) == E_INVALIDARG, "invalid GPU initialize");
    Check(FAILED(gpu->Submit(0, 333333, 1, true, {})), "failed GPU initialization disables submit");
}
void EffectGpuTest() {
    GpuScene gpu;
    Hr(gpu.Initialize(160, 90, 1), "effect renderer initialize");
    effects::State control;
    Pixels previous;
    auto frame = [&](unsigned index, std::int64_t animation, std::uint64_t generation = 1) {
        const auto start = FrameTime(index, 30, 1);
        Hr(gpu.RequestEffect(control.Snapshot(1), &control), "frame-boundary request");
        Hr(gpu.Submit(start, FrameTime(index + 1, 30, 1), generation, true, analysis::Synthetic(animation, 1),
                      animation),
           "effect frame");
        auto image = Read(gpu, 160, 90);
        Check(gpu.LiveEffects() <= 2 && gpu.EffectBytes() <= 256ull * 1024 * 1024,
              "bounded live effect states");
        control.Publish(gpu.EffectStatus());
        return image;
    };
    unsigned index = 0;
    for (; index < 8; ++index)
        previous = frame(index, FrameTime(index, 30, 1));
    ZPEffectSelection selection{sizeof(selection),     1, 1, 0, 150, ZP_EFFECT_SEED_EXPLICIT, {}, 123,
                                ZP_EFFECT_ANY_REVISION};
    std::uint64_t serial = 0;
    Hr(control.Select(&selection, &serial), "new ribbon preparation");
    for (unsigned step = 0; step < 40; ++step, ++index) {
        previous = frame(index, FrameTime(index, 30, 1));
        const auto& status = gpu.EffectStatus();
        Check(status.transitionMode == 0 && status.progress == 1, "legacy fade request cuts directly");
    }
    Check(gpu.EffectStatus().serial == serial, "prepared selection committed");
    selection.seed = 456;
    selection.transitionMilliseconds = 1000;
    Hr(control.Select(&selection, &serial), "interrupted transition request");
    auto obsolete = serial;
    for (unsigned i = 0; i < 3; ++i, ++index)
        previous = frame(index, FrameTime(index, 30, 1));
    selection.seed = 789;
    Hr(control.Select(&selection, &serial), "latest request replaces preparing state");
    for (unsigned i = 0; i < 20; ++i, ++index) {
        previous = frame(index, FrameTime(index, 30, 1));
        Check(gpu.EffectStatus().serial != obsolete, "obsolete preparation never activates");
    }
    Check(gpu.EffectStatus().serial == serial, "latest preparation completes");
    const auto frozenTime = FrameTime(index - 1, 30, 1);
    const auto progress = gpu.EffectStatus().progress;
    for (unsigned i = 0; i < 4; ++i, ++index)
        previous = frame(index, frozenTime);
    Check(gpu.EffectStatus().progress == progress, "paused animation time cannot advance transition");
    gpu.FailNextPreparation();
    selection.seed = 999;
    Hr(control.Select(&selection, &serial), "injected preparation failure request");
    const auto failed = frame(index++, frozenTime);
    Check(gpu.EffectStatus().serial == serial && gpu.EffectStatus().result == E_OUTOFMEMORY &&
              gpu.LiveEffects() == 1,
          "failure releases incoming state and retains active effect");
    unsigned difference = 0;
    for (std::size_t p = 0; p < failed.size(); ++p)
        difference = std::max(difference, unsigned(std::abs(int(failed[p]) - previous[p])));
    Check(difference <= 1, "failed preparation retains frozen healthy output");
    previous = frame(index++, frozenTime, 2);
    Check(gpu.EffectStatus().transitionMode == 0 && gpu.EffectStatus().progress == 1,
          "generation reset cancels old transition history");
    CheckImage(previous, 160, 90, 640);
}
void Export(const std::filesystem::path& directory, SceneTuning tuning = {}) {
    std::filesystem::create_directories(directory);
    constexpr unsigned width = 960, height = 540;
    for (bool silence : {false, true}) {
        auto gpu = std::make_unique<GpuScene>();
        Hr(gpu->Initialize(width, height, 1, tuning), "export GPU initialize");
        auto cpu = std::make_unique<CpuScene>();
        auto config = ZPAudVizDefaultConfiguration();
        config.width = width;
        config.height = height;
        config.viewportWidth = 480;
        config.viewportHeight = 270;
        Hr(cpu->Initialize(config, tuning), "export CPU initialize");
        const auto raster = cpu->Size();
        Pixels gpuPixels, cpuPixels(raster.width * raster.height * 4);
        // Bounded offline replay for appearance, not a timed throughput run.
        for (unsigned i = 0; i <= 30; ++i) {
            const auto t = 30000000 + FrameTime(i, 30, 1);
            auto f = analysis::Synthetic(t, 1);
            if (silence) {
                f = {};
                f.time = t;
                f.mode = analysis::Mode::Real;
                f.realBlend = 1;
                f.silence = true;
            }
            Hr(gpu->Submit(t, t + 333333, 1, true, f), "export GPU submit");
            gpuPixels = Read(*gpu, width, height);
            if (i % 2 == 0)
                cpu->Render(t, cpuPixels.data(), raster.width * 4, false, f, 1);
        }
        const auto stem = silence ? L"silence" : L"synthetic";
        WritePng(directory / (std::wstring(stem) + L"-gpu.png"), gpuPixels, width, height);
        WritePng(directory / (std::wstring(stem) + L"-cpu.png"), cpuPixels, raster.width, raster.height);
    }
}
void ExportAudio(const std::filesystem::path& directory, const wchar_t* mp3) {
    std::filesystem::create_directories(directory / L"gpu");
    std::filesystem::create_directories(directory / L"cpu");
    constexpr unsigned width = 640, height = 360, frames = 210;
    constexpr LONGLONG origin = 200000000;
    OfflineAudio audio(mp3, origin);
    auto gpu = std::make_unique<GpuScene>();
    Hr(gpu->Initialize(width, height, 1), "MP3 export GPU initialize");
    auto cpu = std::make_unique<CpuScene>();
    auto config = ZPAudVizDefaultConfiguration();
    config.width = config.viewportWidth = width;
    config.height = config.viewportHeight = height;
    Hr(cpu->Initialize(config), "MP3 export CPU initialize");
    Pixels gpuPixels, cpuPixels(width * height * 4);
    analysis::FeatureSmoother smoother;
    unsigned real = 0;
    for (unsigned i = 0; i < frames; ++i) {
        const auto time = origin + FrameTime(i, 30, 1);
        const auto f = smoother.Apply(audio.At(time));
        Check(f.analyzedThrough <= time, "MP3 causal features");
        if (f.mode == analysis::Mode::Real && f.realBlend > 0.99f)
            ++real;
        Hr(gpu->Submit(time, origin + FrameTime(i + 1, 30, 1), 1, true, f), "MP3 export GPU submit");
        gpuPixels = Read(*gpu, width, height);
        if (i % 2 == 0) {
            cpu->Render(time, cpuPixels.data(), width * 4, false, f, 1);
            if (i >= 30) {
                wchar_t name[32];
                swprintf_s(name, L"%03u.png", (i - 30) / 2);
                WritePng(directory / L"gpu" / name, gpuPixels, width, height);
                WritePng(directory / L"cpu" / name, cpuPixels, width, height);
            }
        }
    }
    Check(real > frames / 2, "MP3 export uses real audio analysis");
    CheckImage(gpuPixels, width, height, width * 4);
    CheckImage(cpuPixels, width, height, width * 4);
    WritePng(directory / L"mp3-gpu.png", gpuPixels, width, height);
    WritePng(directory / L"mp3-cpu.png", cpuPixels, width, height);
}
#include "PilotCases.h"
#include "ProjectMCases.h"
#include "ScriptCases.h"
#include "AudioResponseCases.h"
#include "ExpansionCases.h"
} // namespace
int wmain(int argc, wchar_t** argv) {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com))
        return 2;
    int result = 0;
    try {
        Check(argc >= 2, "scene_tests cpu|gpu|export <directory>|export-audio <directory> <mp3>");
        const std::wstring mode = argv[1];
        if (mode == L"trace-audio" && argc == 4) {
            Hr(MFStartup(MF_VERSION), "trace audio startup");
            try {
                OfflineAudio audio(argv[3], 200000000);
                analysis::FeatureSmoother smoother;
                effects::MusicResponse response;
                effects::PulseGate before, after;
                std::ofstream csv{std::filesystem::path(argv[2])};
                Check(bool(csv), "trace destination");
                csv << "seconds,real,rms,bass,mid,treble,onset,visualBass,visualMid,visualTreble,energy,punch,drive,oldPulse,newPulse,lowAttack,midAttack,highAttack,centroid\n";
                for (unsigned i = 0; i < 1800; ++i) {
                    const auto time = 200000000 + FrameTime(i, 30, 1);
                    const auto f = smoother.Apply(audio.At(time));
                    response.Update(f, 1.0f / 30, i == 0);
                    before.Update(f.onset, 1.0f / 30, i == 0);
                    after.Update(response.onset, 1.0f / 30, i == 0);
                    csv << double(time)/10000000 << ',' << (f.mode == analysis::Mode::Real && f.realBlend > .99f)
                        << ',' << (f.rmsLeft+f.rmsRight)*.5f << ',' << f.bass << ',' << f.mid
                        << ',' << f.treble << ',' << f.onset << ',' << response.levels[0]
                        << ',' << response.levels[1] << ',' << response.levels[2]
                        << ',' << response.energy << ',' << response.punch << ',' << response.drive
                        << ',' << (before.Age() == 0) << ',' << (after.Age() == 0)
                        << ',' << response.accents[0] << ',' << response.accents[1] << ',' << response.accents[2]
                        << ',' << response.centroid << '\n';
                }
                Check(bool(csv), "trace write");
            } catch (...) { MFShutdown(); throw; }
            Hr(MFShutdown(), "trace audio shutdown");
        }
        else if (mode == L"projectm-track" && (argc == 3 || argc == 5)) {
            const unsigned effectId = argc == 5 ? std::stoul(argv[3], nullptr, 0) : effects::ProjectMId;
            Hr(MFStartup(MF_VERSION), "projectM offline decoder");
            try { ProjectMTrackTest(argv[2], effectId, argc == 5 ? argv[4] : L""); }
            catch (...) { MFShutdown(); throw; }
            Hr(MFShutdown(), "projectM decoder shutdown");
        }
        else if (mode == L"projectm-sync") ProjectMSyncTest();
        else if (mode == L"projectm-pulses" && argc == 3)
            ProjectMPulsePairs(std::stoul(argv[2], nullptr, 0));
        else if (mode == L"expansion-performance" && argc == 7)
            ExpansionPerformance(argv[2], unsigned(std::stoul(argv[3])), unsigned(std::stoul(argv[4])),
                                 unsigned(std::stoul(argv[5])), unsigned(std::stoul(argv[6])));
        else if (mode == L"expansion-review" && (argc == 6 || argc == 7)) {
            Hr(MFStartup(MF_VERSION), "expansion offline decoder startup");
            try { ExpansionReview(argv[2], argv[3], unsigned(std::stoul(argv[4])), unsigned(std::stoul(argv[5])),
                                  argc == 7 ? unsigned(std::stoul(argv[6])) : 20); }
            catch (...) { MFShutdown(); throw; }
            Hr(MFShutdown(), "expansion offline decoder shutdown");
        }
        else if (mode == L"audio-response" && (argc == 3 || argc == 5))
            AudioResponseAudit(argv[2], argc == 5 ? unsigned(std::stoul(argv[3])) : 0,
                               argc == 5 ? unsigned(std::stoul(argv[4])) : UINT_MAX);
        else if (mode == L"track-response" && argc == 4) {
            Hr(MFStartup(MF_VERSION), "track response audio startup");
            try { TrackResponseAudit(argv[2],argv[3]); }
            catch (...) { MFShutdown(); throw; }
            Hr(MFShutdown(), "track response audio shutdown");
        }
        else if (mode == L"cpu")
            CpuTest();
        else if (mode == L"gpu")
            GpuTest();
        else if (mode == L"effects")
            EffectGpuTest();
        else if (mode == L"script-test" && argc >= 4)
            ScriptTest(argv[2], std::wstring(argv[3])==L"green", argc>4 ? argv[4] : L"");
        else if (mode == L"startup-selection")
            StartupSelectionTest();
        else if (mode == L"pilot")
            PilotTest(false);
        else if (mode == L"pilot-profiles")
            PilotTest(true);
        else if (mode == L"pilot-state")
            PilotStateTest();
        else if(mode==L"library-family" && argc==3)PilotTest(false,unsigned(std::stoul(argv[2])));
        else if(mode==L"library-state" && argc==3)PilotStateTest(unsigned(std::stoul(argv[2])));
        else if(mode==L"library-pairs")NativePairs(argc==3?unsigned(std::stoul(argv[2])):0);
        else if(mode==L"transition-orientation")TransitionOrientation();
        else if ((mode == L"export-detail" || mode == L"export-still") && argc == 5) {
            Hr(MFStartup(MF_VERSION), "detail audio startup");
            try { ExportPilot(argv[2], mode == L"export-detail" ? 2560 : 960,
                              mode == L"export-detail" ? 1440 : 540, 60, argv[4], 0, 30,
                              unsigned(std::stoul(argv[3])), true); }
            catch (...) { MFShutdown(); throw; }
            Hr(MFShutdown(), "detail audio shutdown");
        }
        else if (mode == L"export-library" && (argc==9 || argc==10)) {
            if(argc==10)Hr(MFStartup(MF_VERSION),"library audio startup");
            try { ExportPilot(argv[2],unsigned(std::stoul(argv[3])),unsigned(std::stoul(argv[4])),unsigned(std::stoul(argv[5])),argc==10?argv[9]:nullptr,unsigned(std::stoul(argv[7])),unsigned(std::stoul(argv[6])),unsigned(std::stoul(argv[8]))); }
            catch(...){if(argc==10)MFShutdown();throw;}
            if(argc==10)MFShutdown();
        }
        else if (mode == L"export-pilot" && (argc == 6 || argc == 7))
            ExportPilot(argv[2],unsigned(std::stoul(argv[3])),unsigned(std::stoul(argv[4])),unsigned(std::stoul(argv[5])),nullptr,argc==7?unsigned(std::stoul(argv[6])):0);
        else if (mode == L"export-pilot-audio" && (argc == 7 || argc == 8)) {
            Hr(MFStartup(MF_VERSION),"pilot offline decoder startup");
            try { ExportPilot(argv[2],unsigned(std::stoul(argv[3])),unsigned(std::stoul(argv[4])),unsigned(std::stoul(argv[5])),argv[6],argc==8?unsigned(std::stoul(argv[7])):0); }
            catch(...) { MFShutdown();throw; }
            Hr(MFShutdown(),"pilot offline decoder shutdown");
        }
        else if (mode == L"export" && argc == 3)
            Export(argv[2]);
        else if (mode == L"export" && argc == 5) {
            wchar_t* end = nullptr;
            SceneTuning tuning;
            tuning.energy = std::wcstof(argv[3], &end);
            Check(end != argv[3] && !*end && std::isfinite(tuning.energy) && tuning.energy >= 0 &&
                      tuning.energy <= 4,
                  "energy range 0..4");
            tuning.palette = std::wcstof(argv[4], &end);
            Check(end != argv[4] && !*end && std::isfinite(tuning.palette) && std::abs(tuning.palette) <= 1,
                  "palette range -1..1");
            Export(argv[2], tuning);
        } else if (mode == L"export-audio" && argc == 4) {
            Hr(MFStartup(MF_VERSION), "offline decoder startup");
            try {
                ExportAudio(argv[2], argv[3]);
            } catch (...) {
                MFShutdown();
                throw;
            }
            Hr(MFShutdown(), "offline decoder shutdown");
        } else
            Check(false, "scene arguments");
        std::puts(mode == L"expansion-performance"
            ? "PASS: bounded offscreen render/readback service measurements (not renderer presentation FPS)"
            : "PASS: scene correctness/export (no performance measurements)");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        result = 1;
    }
    CoUninitialize();
    return result;
}
