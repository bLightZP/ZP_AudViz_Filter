// Included inside SceneTests.cpp's namespace; offline readback, no presentation/FPS claims.
const std::vector<unsigned> PilotIds = [] {
    std::vector<unsigned> ids;
    for (unsigned i = 0; i < effects::Count(); ++i)
        if (effects::At(i)->id != ZP_EFFECT_RIBBON && !effects::IsProjectM(effects::At(i)->id)) ids.push_back(effects::At(i)->id);
    return ids;
}();
void CheckNative(const Pixels& pixels, unsigned width, unsigned height) {
    unsigned lit = 0;
    unsigned low = 255, high = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        Check(pixels[i + 3] == 255, "native opaque output");
        const auto light = std::max({pixels[i], pixels[i + 1], pixels[i + 2]});
        if (light > 50)
            ++lit;
        low = std::min(low, unsigned(light));
        high = std::max(high, unsigned(light));
    }
    Check(high > 0, "native nonblack output");
    if (width >= 32 && height >= 32)
        Check(lit > std::max(1u, width * height / 3000) && high > low + 12, "native nonempty composition");
}
effects::Request SelectPilot(effects::State& state, unsigned id, unsigned quality = 1, unsigned fade = 0) {
    ZPEffectSelection selection{sizeof(selection),     1, id, quality, fade, ZP_EFFECT_SEED_EXPLICIT, {}, 731,
                                ZP_EFFECT_ANY_REVISION};
    std::uint64_t serial = 0;
    Hr(state.Select(&selection, &serial), "pilot select");
    return state.Snapshot(1);
}
void Activate(GpuScene& gpu, effects::State& state, unsigned width, unsigned height, LONGLONG& time) {
    const auto request = state.Snapshot(1);
    Hr(gpu.RequestEffect(request, &state), "pilot queue");
    const auto deadline = GetTickCount64()+15000;
    for (unsigned i = 0; GetTickCount64()<deadline; ++i) {
        const auto hr = gpu.Submit(time, time + 333333, 1, true, analysis::Synthetic(time, 731));
        Hr(hr, "pilot prepare");
        if (hr == S_OK)
            Read(gpu, width, height);
        state.Publish(gpu.EffectStatus());
        time += 333333;
        if (gpu.EffectStatus().preparing && !gpu.EffectStatus().activeId) Sleep(1);
        if (gpu.EffectStatus().serial == request.serial) {
            Hr(gpu.EffectStatus().result, "pilot preparation result");
            Check(gpu.EffectStatus().activeId == request.id, "pilot active identity");
            return;
        }
    }
    Check(false, "bounded pilot preparation");
}
std::vector<unsigned> SceneIds(unsigned family = 0) {
    std::vector<unsigned> ids;
    for (auto id : PilotIds)
        if (!family || effects::Find(id)->family == family)
            ids.push_back(id);
    return ids;
}
void StartupSelectionTest() {
    constexpr unsigned width = 64, height = 36;
    for (auto id : PilotIds) {
        effects::State state;
        const auto request = SelectPilot(state, id, 0, 1500);
        for (unsigned session = 0; session < 2; ++session) {
            state.Inactive();
            GpuScene gpu;
            Hr(gpu.Initialize(width, height, 731, {}, true), "startup GPU");
            Hr(gpu.RequestEffect(state.Snapshot(1), &state), "restore selected effect");
            bool presented = false;
            const auto deadline = GetTickCount64()+15000;
            for (unsigned step = 0; GetTickCount64()<deadline; ++step) {
                const auto time = FrameTime(step, 30, 1);
                const auto hr = gpu.Submit(time, time + 333333, session + 1, true,
                                           analysis::Synthetic(time, 731));
                Hr(hr, "startup preparation");
                if (hr == S_OK) {
                    const auto pixels = Read(gpu, width, height);
                    if (!gpu.EffectStatus().activeId && gpu.EffectStatus().preparing) {
                        Sleep(1); // Queued external shader: the first sample may be the compilation message.
                        continue;
                    }
                    for (std::size_t pixel = 3; pixel < pixels.size(); pixel += 4)
                        Check(pixels[pixel] == 255, "first native frame is fully rendered and opaque");
                    Hr(gpu.ValidateEffectState(), "finite first-frame effect state");
                    Check(gpu.EffectStatus().activeId == id, "first frame must use selected effect, never bootstrap ribbon");
                    Check(gpu.EffectStatus().transitionMode == 0 && gpu.EffectStatus().progress == 1,
                          "restored selection has no bootstrap crossfade");
                    Check(gpu.EffectStatus().serial == request.serial, "seek preserves selection revision");
                    presented = true;
                } else {
                    Check(!gpu.HasPending(), "no bootstrap frame queued during preparation");
                    Check(gpu.EffectStatus().activeId == 0 && gpu.EffectStatus().preparing,
                          "unpresented selection reports pending/inactive");
                }
                state.Publish(gpu.EffectStatus());
                if (presented)
                    break;
            }
            Check(presented, "bounded first selected frame after startup/seek");
            Hr(gpu.ValidateDeviceMessages(), "startup D3D validation");
        }
    }
    effects::State state;
    GpuScene gpu;
    Hr(gpu.Initialize(width, height, 731, {}, true), "cancelled startup GPU");
    SelectPilot(state, 1032, 0, 1500);
    Hr(gpu.RequestEffect(state.Snapshot(1), &state), "slow startup request");
    for (unsigned i = 0; i < 3; ++i)
        Check(gpu.Submit(i * 333333, (i + 1) * 333333, 1, true, {}) == S_FALSE,
              "partial startup remains unpresented");
    const auto latest = SelectPilot(state, 1033, 0, 1500);
    Hr(gpu.RequestEffect(latest, &state), "replace startup selection");
    bool ready = false;
    for (unsigned i = 3; i < 128; ++i) {
        const auto hr = gpu.Submit(i * 333333, (i + 1) * 333333, i < 5 ? 1 : 2, true, {});
        Hr(hr, "startup generation change");
        if (hr == S_OK) {
            Read(gpu, width, height);
            Check(gpu.EffectStatus().activeId == latest.id && gpu.EffectStatus().serial == latest.serial &&
                      gpu.EffectStatus().transitionMode == 0,
                  "latest startup request survives a seek during preparation");
            ready = true;
            break;
        }
        Check(!gpu.HasPending(), "cancelled startup never queues a default frame");
    }
    Check(ready, "startup preparation is not restarted indefinitely");
    Hr(gpu.ValidateDeviceMessages(), "cancelled startup D3D validation");
}
void PilotTest(bool profiles, unsigned family = 0) {
    unsigned pluginCount = 0;
    for (unsigned i = 0; i < effects::Count(); ++i)
        if (effects::IsProjectM(effects::At(i)->id)) ++pluginCount;
    Check(effects::Count() == PilotIds.size() + 1 + pluginCount && effects::At(0)->id == ZP_EFFECT_RIBBON,
          "all native implementations plus ribbon");
    if (!profiles)
        for (const auto dimensions : {std::pair<unsigned, unsigned>{161, 91}, {83, 151}, {241, 67}, {3, 5}}) {
            const auto width = dimensions.first, height = dimensions.second;
            auto gpu = std::make_unique<GpuScene>();
            Hr(gpu->Initialize(width, height, 731, {}, true), "pilot debug GPU initialize");
            effects::State state;
            LONGLONG time = 0;
            for (const auto id : SceneIds(family)) {
                std::printf("Checking %u at %ux%u\n", id, width, height);
                std::fflush(stdout);
                SelectPilot(state, id);
                Activate(*gpu, state, width, height, time);
                const LONGLONG fixed = 900000000;
                auto f = analysis::Synthetic(fixed, 731);
                Hr(gpu->Submit(fixed, fixed + 333333, 2, true, f), "pilot generation reset");
                auto first = Read(*gpu, width, height);
                CheckNative(first, width, height);
                f.bass = std::numeric_limits<float>::quiet_NaN();
                f.mid = INFINITY;
                f.treble = -INFINITY;
                f.left.fill(NAN);
                f.bands.fill(INFINITY);
                Hr(gpu->Submit(fixed + 333333, fixed + 666666, 2, true, f), "nonfinite pilot features");
                Read(*gpu, width, height);
                f = analysis::Synthetic(fixed, 731);
                Hr(gpu->Submit(fixed, fixed + 333333, 3, true, f), "pilot deterministic reset");
                auto replay = Read(*gpu, width, height);
                unsigned difference = 0;
                for (std::size_t p = 0; p < first.size(); ++p)
                    difference = std::max(difference, unsigned(std::abs(int(first[p]) - replay[p])));
                Check(difference <= 2, "pilot reset rejects old history");
                Hr(gpu->Submit(fixed + 333333, fixed + 666666, 3, true, f, fixed), "pilot frozen animation");
                auto paused = Read(*gpu, width, height);
                Check(paused == replay, "pilot pause freezes simulation and animation");
                Check(gpu->LiveEffects() <= 2 && gpu->EffectBytes() <= 256ull * 1024 * 1024,
                      "pilot resource envelope");
                const LONGLONG extreme = INT64_MAX - 100000000;
                Hr(gpu->Submit(extreme, extreme + 333333, 4, true, analysis::Synthetic(extreme, 731)),
                   "pilot extreme timestamp");
                Read(*gpu, width, height);
                Hr(gpu->ValidateDeviceMessages(), "pilot D3D debug validation");
                Hr(gpu->ValidateEffectState(), "pilot finite internal float state");
                time = fixed + 666666;
            }
        }
    if (!profiles)
        return;
    // Profile changes are structural, but all three profiles preserve identity.
    auto gpu = std::make_unique<GpuScene>();
    Hr(gpu->Initialize(160, 90, 731, {}, true), "quality debug GPU");
    effects::State state;
    LONGLONG time = 0;
    for (auto id : SceneIds(family))
        for (unsigned quality : {0u, 2u}) {
            SelectPilot(state, id, quality);
            Activate(*gpu, state, 160, 90, time);
            Check(gpu->EffectStatus().quality == quality, "effective pilot profile");
            Hr(gpu->ValidateDeviceMessages(), "profile D3D debug validation");
        }
    SelectPilot(state, 1033, 0);
    Activate(*gpu, state, 160, 90, time);
    Pixels forms[2];
    for (unsigned i = 0; i < 2; ++i) {
        auto request = state.Snapshot(1);
        ZPEffectParameterBatch batch{sizeof(batch), 1, 1033, 1, request.serial, {}};
        ZPEffectParameterValue value{1, 0, i ? 1.5f : .75f, 0};
        std::uint64_t serial = 0;
        Hr(state.Set(&batch, &value, &serial), "Low mushroom scale control");
        Activate(*gpu, state, 160, 90, time);
        const LONGLONG t = 900000000;
        Hr(gpu->Submit(t, t + 333333, 10 + i, true, analysis::Synthetic(t, 731)), "Low form comparison");
        forms[i] = Read(*gpu, 160, 90);
        time = t + 333333;
    }
    Check(forms[0] != forms[1], "Low profile preserves meaningful mushroom form control");
    SelectPilot(state, 1063, 2);
    Activate(*gpu, state, 160, 90, time);
    const auto healthyBytes = gpu->EffectBytes();
    auto request = SelectPilot(state, 1032);
    Hr(gpu->RequestEffect(request, &state), "partial native preparation");
    gpu->FailNextPreparation(4); // Fail after resources have been allocated.
    for (unsigned i = 0; i < 32 && gpu->EffectStatus().serial != request.serial; ++i) {
        Hr(gpu->Submit(time, time + 333333, 1, true, analysis::Synthetic(time, 731)),
           "partial preparation frame");
        Read(*gpu, 160, 90);
        time += 333333;
    }
    Check(gpu->EffectStatus().serial == request.serial && gpu->EffectStatus().result == E_OUTOFMEMORY &&
              gpu->EffectStatus().activeId == 1063 && gpu->LiveEffects() == 1 &&
              gpu->EffectBytes() == healthyBytes,
          "partial stateful preparation releases resources and retains healthy effect");
    SelectPilot(state, 1032);
    Hr(gpu->RequestEffect(state.Snapshot(1), &state), "obsolete simulation preparation");
    for (unsigned i = 0; i < 3; ++i) {
        Hr(gpu->Submit(time, time + 333333, 1, true, analysis::Synthetic(time, 731)),
           "obsolete warmup frame");
        Read(*gpu, 160, 90);
        time += 333333;
        Check(gpu->LiveEffects() <= 2, "bounded obsolete preparation");
    }
    SelectPilot(state, 1057);
    Activate(*gpu, state, 160, 90, time);
    Check(gpu->LiveEffects() == 1 && gpu->EffectStatus().activeId == 1057,
          "latest request replaces partial simulation without a third live scene");
    Hr(gpu->ValidateDeviceMessages(), "partial preparation D3D debug validation");
}
void PilotStateTest(unsigned family = 0) {
    auto gpu = std::make_unique<GpuScene>();
    Hr(gpu->Initialize(3, 5, 731, {}, true), "extreme state GPU");
    effects::State state;
    LONGLONG time = 0;
    for (auto id : SceneIds(family)) {
        auto request = SelectPilot(state, id, 2);
        const auto* definition = effects::Find(id);
        ZPEffectParameterValue values[8]{};
        for (unsigned i = 0; i < definition->parameterCount; ++i)
            values[i] = {definition->parameters[i].id, 0, definition->parameters[i].maximum, 0};
        ZPEffectParameterBatch batch{sizeof(batch), 1, id, definition->parameterCount, request.serial, {}};
        std::uint64_t serial = 0;
        Hr(state.Set(&batch, values, &serial), "extreme parameter batch");
        Activate(*gpu, state, 3, 5, time);
        analysis::Features f{};
        f.mode = analysis::Mode::Real;
        f.realBlend = 1;
        f.rmsLeft = f.rmsRight = f.peak = f.bass = f.mid = f.treble = f.spread = 1;
        f.bands.fill(1);
        f.left.fill(1);
        f.right.fill(-1);
        for (unsigned i = 0; i < 64; ++i) {
            f.onset = i % 8 == 0 ? 1.0f : 0.0f;
            Hr(gpu->Submit(time, time + 666667, 1, true, f), "extreme finite state frame");
            Read(*gpu, 3, 5);
            time += 666667;
        }
        Hr(gpu->ValidateEffectState(), "extreme HDR, simulation and particle buffers remain finite");
        Hr(gpu->ValidateDeviceMessages(), "extreme state debug validation");
    }
}
void TransitionOrientation() {
    constexpr unsigned w=128,h=72;
    GpuScene fade,reference;
    Hr(fade.Initialize(w,h,731,{},true),"fade orientation GPU");
    effects::State faded,plain;LONGLONG time=0;

    for(unsigned id:{1063u,1u,1005u,1063u,1033u,1063u,1034u,1063u}) {
        // Recreate the reference device for every destination. A reference
        // following the same cycle could inherit the same leaked render state.
        Hr(reference.Initialize(w,h,731,{},true),"fresh orientation reference GPU");
        auto a=SelectPilot(faded,id,0,300),b=SelectPilot(plain,id,0,0);
        Hr(fade.RequestEffect(a,&faded),"fade request");Hr(reference.RequestEffect(b,&plain),"reference request");
        bool complete=false;
        for(unsigned i=0;i<100;++i) {
            auto features=analysis::Synthetic(time,731);
            auto ra=fade.Submit(time,time+166667,1,true,features);
            auto rb=reference.Submit(time,time+166667,1,true,features);
            Hr(ra,"fade orientation frame");Hr(rb,"reference orientation frame");
            Pixels baseline;if(rb==S_OK)baseline=Read(reference,w,h);
            if(ra==S_OK) {
                auto image=Read(fade,w,h);
                const auto& status=fade.EffectStatus();
                Check(!status.transitionMode && status.progress==1,"a nonzero fade request still cuts directly");
                if(status.serial==a.serial && !status.transitionMode) {
                    Check(!baseline.empty() && image==baseline,"cycled destination matches a fresh-device render without mirroring");complete=true;
                }
            }
            time+=166667;
            if(complete)break;
        }
        Check(complete,"bounded transition completion");
        time+=166667;
    }
    Hr(fade.ValidateDeviceMessages(),"transition D3D validation");
    Hr(reference.ValidateDeviceMessages(),"reference D3D validation");
}
void NativePairs(unsigned family=0) {
    constexpr unsigned width = 64, height = 36;
    auto gpu = std::make_unique<GpuScene>();
    Hr(gpu->Initialize(width, height, 731, {}, true), "pair GPU");
    effects::State state;
    LONGLONG time = 0;
    Pixels last;
    unsigned pairs = 0;
    const auto apply = [&](unsigned id, unsigned fade) {
        const auto request = SelectPilot(state, id, 0, fade);
        Hr(gpu->RequestEffect(request, &state), "pair request");
        bool active = false;
        for (unsigned step = 0; step < 128; ++step) {
            const auto hr = gpu->Submit(time, time + 333333, 1, true, analysis::Synthetic(time, 731));
            Hr(hr, "pair frame");
            if (hr == S_FALSE) {
                time += 333333;
                continue;
            }
            auto pixels = Read(*gpu, width, height);
            state.Publish(gpu->EffectStatus());
            time += 333333;
            Check(gpu->LiveEffects() <= 2 && gpu->EffectBytes() <= 256ull * 1024 * 1024, "pair resource cap");
            if (gpu->EffectStatus().serial == request.serial) {
                Hr(gpu->EffectStatus().result, "pair preparation");
                Check(gpu->EffectStatus().activeId == id, "pair active ID");
                Check(gpu->EffectStatus().transitionMode == 0, "pair activates without a composite pass");
                last = std::move(pixels);
                active = true;
                break;
            }
            last = std::move(pixels);
        }
        Check(active, "bounded pair preparation");
        for (unsigned i = 0; i < 2; ++i) {
            Hr(gpu->Submit(time, time + 333333, 1, true, analysis::Synthetic(time, 731)), "pair fade");
            last = Read(*gpu, width, height);
            time += 333333;
        }
        Check(gpu->EffectStatus().transitionMode == 0, "pair fade completes");
        Hr(gpu->ValidateDeviceMessages(), "pair D3D validation");
    };
    for (auto from : SceneIds(family)) {
        apply(from, 0);
        for (auto to : PilotIds)
            if (to != from) {
                apply(to, 50);
                ++pairs;
                apply(from, 0);
            }
        Hr(gpu->ValidateEffectState(), "pair released state remains finite");
        std::printf("Checked outgoing %u (%u directed pairs)\n", from, pairs);
        std::fflush(stdout);
    }
    Check(pairs == SceneIds(family).size() * (PilotIds.size() - 1),
          "all requested distinct native directed pairs");
}
void ExportPilot(const std::filesystem::path& directory, unsigned width, unsigned height, unsigned frames,
                 const wchar_t* audioPath = nullptr, unsigned palette = 0, unsigned fps = 15,
                 unsigned only = 0, bool stillOnly = false) {
    Check(width >= 3 && height >= 3 && width <= 2560 && height <= 2560 &&
              std::uint64_t(width) * height <= 2560ull * 1440 && frames >= 1 && frames <= fps * 20 &&
              palette <= 2 && (fps == 15 || fps == 30) && (!only || effects::Find(only)),
          "bounded pilot export arguments");
    std::filesystem::create_directories(directory);
    for (const auto id : PilotIds) {
        if (only && id != only)
            continue;
        std::printf("Exporting %u at %ux%u\n", id, width, height);
        std::fflush(stdout);
        auto gpu = std::make_unique<GpuScene>();
        Hr(gpu->Initialize(width, height, 731), "pilot export initialize");
        effects::State state;
        auto request = SelectPilot(state, id);
        LONGLONG preparation = 0;
        if (palette) {
            ZPEffectParameterBatch batch{sizeof(batch), 1, id, 1, request.serial, {}};
            ZPEffectParameterValue value{4, 0, float(palette), 0};
            std::uint64_t serial = 0;
            Hr(state.Set(&batch, &value, &serial), "pilot variation");
        }
        Activate(*gpu, state, width, height, preparation);
        const auto folder = directory / effects::Find(id)->key;
        std::filesystem::create_directories(folder);
        std::unique_ptr<OfflineAudio> audio;
        if (audioPath)
            audio = std::make_unique<OfflineAudio>(audioPath, 200000000);
        analysis::FeatureSmoother smoother;
        unsigned realFrames = 0;
        float maximumRms = 0, maximumBass = 0, maximumTreble = 0;
        Pixels pixels;
        for (unsigned i = 0; i < frames; ++i) {
            const LONGLONG time = 200000000 + FrameTime(i, fps, 1);
            auto f = audio ? smoother.Apply(audio->At(time)) : analysis::Synthetic(time, 731);
            if (audio) {
                Check(f.analyzedThrough <= time, "pilot causal audio features");
                if (f.mode == analysis::Mode::Real && f.realBlend > .99f)
                    ++realFrames;
            }
            maximumRms = std::max(maximumRms, (f.rmsLeft + f.rmsRight) * .5f);
            maximumBass = std::max(maximumBass, f.bass);
            maximumTreble = std::max(maximumTreble, f.treble);
            Hr(gpu->Submit(time, 200000000 + FrameTime(i + 1, fps, 1), 5, true, f), "pilot offline frame");
            pixels = Read(*gpu, width, height);
            wchar_t filename[32];
            swprintf_s(filename, L"%03u.png", i);
            if (!stillOnly)
                WritePng(folder / filename, pixels, width, height);
        }
        CheckNative(pixels, width, height);
        if (audio)
            Check(realFrames > frames / 2, "pilot export uses real decoded features");
        WritePng(directory / (std::string(effects::Find(id)->key) + ".png"), pixels, width, height);
        std::ofstream record(directory / (std::string(effects::Find(id)->key) + "-features.json"));
        record << "{\"kind\":\"offline scene-buffer export\",\"seed\":731,\"quality\":1,\"palette\":"
               << palette << ",\"width\":" << width << ",\"height\":" << height << ",\"frameRate\":" << fps
               << ",\"frames\":" << frames
               << ",\"timeOrigin100ns\":200000000,\"realFeatureFrames\":" << realFrames
               << ",\"maximumRms\":" << maximumRms << ",\"maximumBass\":" << maximumBass
               << ",\"maximumTreble\":" << maximumTreble << "}\n";
        Check(bool(record), "pilot feature metadata write");
        // A true digital-silence reset, separate from unsupported synthetic input.
        analysis::Features silence{};
        silence.mode = analysis::Mode::Real;
        silence.realBlend = 1;
        silence.silence = true;
        for (unsigned i = 0; i < 16; ++i) {
            const LONGLONG time = 200000000 + FrameTime(i, fps, 1);
            Hr(gpu->Submit(time, 200000000 + FrameTime(i + 1, fps, 1), 6, true, silence),
               "pilot silence frame");
            pixels = Read(*gpu, width, height);
        }
        WritePng(directory / (std::string(effects::Find(id)->key) + "-silence.png"), pixels, width, height);
    }
}
