// Offscreen timing regression. Both engines see identical graph timestamps.
// One gets silence and the other gets known bursts decoded ahead of presentation.
void ProjectMSyncTest() {
    constexpr unsigned width = 192, height = 108;
    constexpr int64_t step = 200000; // 20 ms at 50 fps
    analysis::AudioFormat format{};
    format.encoding = analysis::Encoding::Float;
    format.rate = 48000;
    format.channels = 2;
    format.bytesPerSample = 4;
    format.validBits = 32;
    format.blockAlign = 8;
    format.left[0] = format.right[1] = 1;
    GpuScene quiet, music;
    effects::State quietState, musicState;
    for (auto pair : {std::make_pair(&quiet, &quietState), std::make_pair(&music, &musicState)}) {
        Hr(pair.first->Initialize(width, height, 731), "projectM D3D initialization");
        Hr(pair.first->RequestEffect(SelectPilot(*pair.second, effects::ProjectMId), pair.second),
           "projectM select");
    }
    auto analyzer = std::make_unique<analysis::Analyzer>();
    analysis::PcmWindow silence;
    silence.real = true;
    auto frame = [&](GpuScene& scene, std::int64_t pts, unsigned gen, const analysis::PcmWindow& audio) {
        auto hr = scene.Submit(pts, pts + step, gen, true, {}, pts, false, &audio);
        Hr(scene.EffectStatus().result, "projectM preparation");
        Check(hr == S_OK && scene.EffectStatus().activeId == effects::ProjectMId, "projectM produced frame");
        return Read(scene, width, height);
    };
    unsigned checks = 0;
    for (unsigned gen : {1u, 2u}) {
        const int64_t base = gen == 1 ? 36000000000ll : 100000000ll;
        // Three independently started sequences allow us to compare the first
        // affected pixel frame without previous-burst feedback in the baseline.
        for (unsigned onset : {5u, 13u, 31u}) {
            const int64_t origin = base + onset * 10000000ll;
            const unsigned segment = gen * 100 + onset;
            unsigned packet = 0;
            auto feedAhead = [&](unsigned until) {
                for (; packet <= until; ++packet) {
                    std::array<float, 960> stereo{};
                    for (unsigned i = 0; i < 480; ++i) {
                        const auto sample = packet * 480 + i;
                        // Start 8 ms before the named video frame.
                        if (sample >= onset * 960 - 384 && sample < onset * 960 + 576) {
                            stereo[2 * i] = float(.85 * std::sin(.0576 * sample));
                            stereo[2 * i + 1] = float(.7 * std::cos(.101 * sample));
                        }
                    }
                    const auto start = origin + packet * 100000;
                    analyzer->Capture(reinterpret_cast<const BYTE*>(stereo.data()), sizeof(stereo), format,
                                      start, start + 100000, true, segment);
                    while (analyzer->ProcessOne()) {
                    }
                }
            };
            for (unsigned i = 0; i <= onset; ++i) {
                feedAhead(i * 2 + 8); // decoder already knows the next 80 ms
                const auto pts = origin + i * step;
                auto pcm = analyzer->PcmAt(pts, segment);
                Check(pcm.real && pcm.lastTime <= pts && pts - pcm.lastTime <= 210,
                      "causal projectM stereo window");
                const auto a = frame(quiet, pts, segment, silence);
                const auto b = frame(music, pts, segment, pcm);
                if (i == 0)
                    CheckNative(b, width, height);
                unsigned changed = 0;
                for (size_t k = 0; k < b.size(); k += 4) {
                    if (std::abs(int(a[k]) - b[k]) + std::abs(int(a[k + 1]) - b[k + 1]) +
                            std::abs(int(a[k + 2]) - b[k + 2]) >
                        12)
                        ++changed;
                }
                if (i < onset) {
                    if (changed)
                        std::printf("Before onset %u: frame %u changed %u pixels\n", onset, i, changed);
                    Check(changed == 0, "no early visual response to future audio");
                } else {
                    std::printf("generation %u, frame %u, changed pixels %u\n", gen, i, changed);
                    Check(changed > width * height / 100, "visible response on first frame following onset");
                    Sleep(42);
                    Check(frame(music, pts, segment, silence) == b,
                          "paused media clock freezes image despite changed PCM");
                    ++checks;
                }
            }
        }
    }
    Check(checks == 6, "six independently timed onsets");
    std::puts("PASS: projectM PCM and rendered pixels follow media time, including pause and backward seek");
}

// Randomized presets can differ even when two copies both receive silence.
// Pair pulses with sham events on one continuous instance. Estimate motion just
// before each event, so autonomous animation doesn't count as a response.
void ProjectMPulsePairs(unsigned id) {
    constexpr unsigned width = 224, height = 126, pairs = 14;
    GpuScene scene;
    effects::State state;
    Hr(scene.Initialize(width, height, 731), "pulse comparison GPU");
    Hr(scene.RequestEffect(SelectPilot(state, id), &state), "pulse comparison selection");
    analysis::PcmWindow quiet, tone;
    quiet.real = tone.real = true;
    for (unsigned j = 0; j < tone.Frames; ++j) {
        const double t = (int(j) - int(tone.Frames) + 1) / 48000.0;
        for (unsigned ch = 0; ch < 2; ++ch) {
            constexpr double tau = 6.28318530718;
            tone.samples[j * 2 + ch] = float(.5 * sin(tau * (85 + 12 * ch) * t) +
                .28 * sin(tau * (340 + 70 * ch) * t) + .17 * cos(tau * 2700 * t));
        }
    }
    unsigned index = 0;
    Pixels previous;
    auto advance = [&](bool pulse) {
        const int64_t pts = int64_t(index++) * 10000000 / 30;
        Check(scene.Submit(pts, pts + 333333, 1, true, {}, pts, false, pulse ? &tone : &quiet) == S_OK,
              "pulse comparison produced a frame");
        Check(scene.EffectStatus().activeId == id, "requested preset rendered");
        auto image = Read(scene, width, height);
        unsigned sum = 0;
        if (!previous.empty())
            for (size_t i = 0; i < image.size(); i += 4)
                for (unsigned c = 0; c < 3; ++c)
                    sum += std::abs(int(image[i + c]) - previous[i + c]);
        previous.swap(image);
        Sleep(3);
        return double(sum) / (3 * width * height);
    };
    for (unsigned i = 0; i < 45; ++i)
        advance(false);
    std::mt19937 rng(82733);
    auto event = [&](bool pulse) {
        const unsigned gap = 20 + rng() % 15;
        for (unsigned i = 0; i < gap; ++i)
            advance(false);
        std::array<double, 4> baseline;
        for (auto& value : baseline)
            value = advance(false);
        std::sort(baseline.begin(), baseline.end());
        const double motion = (baseline[1] + baseline[2]) * .5;
        const double before = advance(false) - motion;
        const double onset = advance(pulse) - motion;
        advance(pulse);
        advance(pulse);
        return std::array<double, 2>{before, onset};
    };
    std::array<double, pairs> before{}, onset{};
    unsigned wins = 0;
    for (unsigned i = 0; i < pairs; ++i) {
        const bool pulseFirst = (rng() & 1u) != 0;
        const auto a = event(pulseFirst), b = event(!pulseFirst);
        const double sign = pulseFirst ? 1.0 : -1.0;
        before[i] = sign * (a[0] - b[0]);
        onset[i] = sign * (a[1] - b[1]);
        if (onset[i] > 0) ++wins;
    }
    std::sort(before.begin(), before.end());
    std::sort(onset.begin(), onset.end());
    constexpr unsigned mid = pairs / 2;
    const double pre = (before[mid - 1] + before[mid]) * .5, response = (onset[mid - 1] + onset[mid]) * .5;
    std::printf("First-frame wins %u/%u, median excess RGB change: before %.3f, onset %.3f\n",
                wins, pairs, pre, response);
    Check(wins >= 12 && response > 0.5 + std::abs(pre), "first-frame response exceeds silent control");
}

// Exercise continuous media time with a real decode. Sparse, small offscreen
// frames keep this a correctness test and allow the desktop to stay in use.
void ProjectMTrackTest(const wchar_t* path, unsigned effectId = effects::ProjectMId,
                       const std::filesystem::path& stills = {}) {
    const unsigned width = stills.empty() ? 128 : 384, height = width * 9 / 16;
    if (!stills.empty())
        std::filesystem::create_directories(stills);
    constexpr int64_t step = 2000000; // 200 ms between observations
    OfflineAudio track(path, 0);
    GpuScene music, quiet;
    effects::State a, b;
    for (auto pair : {std::make_pair(&music, &a), std::make_pair(&quiet, &b)}) {
        Hr(pair.first->Initialize(width, height, 731), "track GPU");
        Hr(pair.first->RequestEffect(SelectPilot(*pair.second, effectId), pair.second),
           "track preset");
    }
    analysis::PcmWindow silence;
    silence.real = true;
    for (unsigned i = 1; i <= 350; ++i) {
        const auto pts = i * step;
        const auto pcm = track.PcmAt(pts);
        Check(pcm.real && pcm.lastTime <= pts && pts - pcm.lastTime <= 215,
              "continuous MP3 PCM tracks media PTS");
        Check(music.Submit(pts, pts + step, 1, true, {}, pts, false, &pcm) == S_OK &&
                  quiet.Submit(pts, pts + step, 1, true, {}, pts, false, &silence) == S_OK,
              "track frame produced");
        Check(music.EffectStatus().activeId == effectId && quiet.EffectStatus().activeId == effectId,
              "track preset active");
        auto image = Read(music, width, height);
        auto baseline = Read(quiet, width, height);
        if (i == 50 || i == 200 || i == 350) {
            CheckNative(image, width, height);
            if (!stills.empty())
                WritePng(stills / (std::to_wstring(i / 5) + L"s.png"), image, width, height);
            unsigned changed = 0;
            for (size_t k = 0; k < image.size(); k += 4)
                if (std::abs(int(image[k]) - baseline[k]) + std::abs(int(image[k + 1]) - baseline[k + 1]) +
                        std::abs(int(image[k + 2]) - baseline[k + 2]) >
                    24)
                    ++changed;
            Check(changed > width * height / 100, "visible track signal relative to silent control");
            std::printf("track %u s: PCM age %lld ticks, %u differing pixels\n", i / 5, pts - pcm.lastTime,
                        changed);
        }
        Sleep(3);
    }
}
