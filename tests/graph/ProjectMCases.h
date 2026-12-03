// Test a complete DirectShow graph without connecting an audio device or window.
// A private registry hive isolates the remembered effect from the running player.
void ProjectMGraphSync(Loaded& loaded, unsigned effectId) {
    using Sample = std::pair<REFERENCE_TIME, std::vector<BYTE>>;
    constexpr REFERENCE_TIME onset = 3450000;
    auto run = [&](bool pulse) {
        std::mutex mutex;
        std::vector<Sample> frames;
        Graph g(loaded, true, false, true, false, 160, 90);
        auto* manual = new FixtureClock;
        ComPtr<IReferenceClock> clock;
        clock.Attach(manual);
        manual->fixed = 0;
        ComPtr<IMediaFilter> graphClock;
        Hr(g.graph.As(&graphClock), "graph media clock");
        Hr(graphClock->SetSyncSource(clock.Get()), "steppable graph clock");
        g.video->pin.ribbonImage = false;
        g.video->pin.onVideo = [&](REFERENCE_TIME pts, const BYTE* pixels, size_t bytes) {
            std::lock_guard lock(mutex);
            frames.emplace_back(pts, std::vector<BYTE>(pixels, pixels + bytes));
        };
        ComPtr<IZPAudVizEffects> effects;
        Hr(g.filter.As(&effects), "projectM graph effect interface");
        ZPEffectSelection select{sizeof(select),          1,  effectId, ZP_EFFECT_BALANCED,    0,
                                 ZP_EFFECT_SEED_EXPLICIT, {}, 731,         ZP_EFFECT_ANY_REVISION};
        uint64_t serial = 0;
        Hr(effects->SelectEffect(&select, &serial), "projectM graph selection");
        Hr(g.media->Pause(), "projectM preroll");
        Wait([&] { return g.video->pin.count >= 3; }, 8000, "projectM preroll frames");
        auto status = EffectStatus(effects.Get());
        Hr(status.lastResult, "projectM graph preparation");
        Check(status.activeId == select.effectId, "projectM graph active identity");
        // Deliver half a second of decoded audio before we step the graph clock.
        for (int i = 0; i < 50; ++i) {
            const auto expected =
                g.SendTone(i, 48000, false, pulse && i >= 34 && i < 39, i == 34 ? 240u : 0u);
            Compare(expected, g.audio->pin.observations.back());
            Sleep(2);
        }
        Hr(g.media->Run(), "projectM graph run");
        Hr(g.filter->Run(0), "projectM graph origin");
        for (int i = 1; i <= 23; ++i) {
            manual->fixed = i * 200000ll;
            Wait([&] { return g.video->pin.lastVideoStart >= i * 200000ll; }, 3000,
                 "projectM timestamped frame");
        }
        Hr(g.media->Stop(), "projectM graph stop");
        return frames;
    };
    const auto quiet = run(false);
    const auto music = run(true);
    unsigned before = 0;
    REFERENCE_TIME changedAt = -1, firstAfter = -1;
    for (const auto& [pts, pixels] : music) {
        if (pts < onset - 1000000)
            continue;
        const auto it =
            std::find_if(quiet.begin(), quiet.end(), [pts](const auto& s) { return s.first == pts; });
        Check(it != quiet.end() && it->second.size() == pixels.size(),
              "matching graph sample timestamp and layout");
        unsigned changed = 0;
        for (size_t k = 0; k < pixels.size(); k += 4)
            if (std::abs(int(pixels[k]) - it->second[k]) + std::abs(int(pixels[k + 1]) - it->second[k + 1]) +
                    std::abs(int(pixels[k + 2]) - it->second[k + 2]) >
                18)
                ++changed;
        if (pts < onset) {
            Check(changed == 0, "graph frame anticipates a future audio packet");
            ++before;
        } else {
            if (firstAfter < 0)
                firstAfter = pts;
            if (changed > pixels.size() / 400 && changedAt < 0)
                changedAt = pts;
            if (changedAt >= 0)
                break;
        }
    }
    std::cout << "audio onset=" << onset << " first eligible sample=" << firstAfter
              << " first changed sample=" << changedAt << " (100 ns)\n";
    Check(before >= 3 && firstAfter >= onset && firstAfter - onset < 333334 && changedAt == firstAfter,
          "DirectShow pixels respond on the first eligible video sample");
}

void ProjectMUserPackTest(Loaded& loaded) {
    Graph g(loaded, true, false, true, false, 128, 72);
    g.video->pin.ribbonImage = false;
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "pack effects control");
    ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
    Hr(effects->GetCatalog(&catalog), "custom preset catalog");
    Check(catalog.count == 3, "ribbon and two independently discovered presets");
    unsigned valid = 0, invalid = 0;
    for (unsigned i = 1; i < catalog.count; ++i) {
        ZPEffectInfo info{sizeof(info), 1};
        WCHAR name[80];
        unsigned required = 0;
        Hr(effects->GetEffect(i, &info, name, 80, &required), "custom preset name");
        Check(info.family == 9 && info.parameterCount == 1 && info.paletteCount == 0,
              "external preset metadata");
        if (!wcscmp(name, L"User Tide (projectM)"))
            valid = info.id;
        if (!wcscmp(name, L"Broken (projectM)"))
            invalid = info.id;
    }
    Check(valid && invalid && valid != invalid, "distinct installation-independent identities");
    Hr(g.media->Run(), "user preset graph run");
    uint64_t serial = 0;
    for (unsigned id : {valid, invalid}) {
        ZPEffectSelection selection{sizeof(selection),     1, id, 1, 0, ZP_EFFECT_SEED_EXPLICIT, {}, 7,
                                    ZP_EFFECT_ANY_REVISION};
        Hr(effects->SelectEffect(&selection, &serial), "select user preset");
        Wait([&] { return EffectStatus(effects.Get()).completedSerial == serial; }, 7000, "selection result");
        const auto status = EffectStatus(effects.Get());
        Check(status.activeId == valid &&
                  (id == valid ? SUCCEEDED(status.lastResult) : FAILED(status.lastResult)),
              "healthy preset retained across failure");
        auto expected = g.SendTone(1);
        Compare(expected, g.audio->pin.observations.back());
    }
    Hr(g.media->Stop(), "user preset graph stop");
}
