ZPEffectStatus EffectStatus(IZPAudVizEffects* effects) {
    ZPEffectStatus status{};
    status.size = sizeof(status);
    status.version = 1;
    Hr(effects->GetEffectStatus(&status), "effect status");
    return status;
}
void EffectInterfaceTest(Loaded& loaded, bool faults) {
    Graph g(loaded, true, false, true, false, 160, 90);
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "new effect IID");
    ComPtr<IUnknown> oldIdentity, newIdentity;
    Hr(g.control.As(&oldIdentity), "old control identity");
    Hr(effects.As(&newIdentity), "new control identity");
    Check(oldIdentity == newIdentity, "old/new COM identity");
    ZPEffectCatalogInfo catalog{};
    catalog.size = sizeof(catalog);
    catalog.version = 1;
    Hr(effects->GetCatalog(&catalog), "effect catalog");
    Check(catalog.count >= 1, "available ribbon");
    ZPEffectInfo info{};
    info.size = sizeof(info);
    info.version = 1;
    std::uint32_t required = 0;
    Check(effects->GetEffect(0, &info, nullptr, 0, &required) ==
                  HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) &&
              required > 1 && info.id == 0,
          "metadata length query without partial record");
    WCHAR name[128]{};
    Hr(effects->GetEffect(0, &info, name, 128, &required), "ribbon metadata");
    Check(info.id == 1 && name[required - 1] == 0, "stable ribbon ID and UTF16 terminator");
    ZPEffectParameterInfo parameter{};
    parameter.size = sizeof(parameter);
    parameter.version = 1;
    Hr(effects->GetParameter(1, 0, &parameter, name, 128, &required), "parameter descriptor");
    Check(parameter.id == 1 && parameter.defaultValue == 1, "ribbon defaults");
    ZPEffectPaletteInfo palette{};
    palette.size = sizeof(palette);
    palette.version = 1;
    Hr(effects->GetPalette(1, 2, &palette, name, 128, &required), "palette descriptor");
    Check(palette.parameterId == 3, "palette stable parameter");
    std::uint64_t serial = 0;
    ZPEffectSelection selection{sizeof(selection), 1, 1, 2, 100, ZP_EFFECT_SEED_EXPLICIT, {}, 123, 0};
    Check(effects->SelectEffect(&selection, &serial) == ZP_S_OPERATION_PENDING, "selection enqueue");
    Check(EffectStatus(effects.Get()).pendingId == 1 && EffectStatus(effects.Get()).activeId == 0,
          "preplayback selection remains pending");
    Hr(g.media->Run(), "effect Run");
    Wait([&] { return EffectStatus(effects.Get()).completedSerial == serial; }, 5000,
         "selection applied at frame boundary");
    auto status = EffectStatus(effects.Get());
    Check(status.activeId == 1 && status.effectiveQuality == 2 && status.seed == 123,
          "active selection status");
    const auto before = Status(g.control.Get());
    ComPtr<IZPAudVizTestControl> testing;
    std::int64_t time = 0, endpoint = 0;
    std::uint64_t epoch = 0;
    if (faults) {
        Hr(g.filter.As(&testing), "effect private probe");
        Hr(testing->ProbeTiming(&time, &endpoint, &epoch), "selection epoch before");
    }
    for (unsigned i = 0; i < 32; ++i) {
        selection.seed = 1000 + i;
        selection.expectedRevision = ZP_EFFECT_ANY_REVISION;
        selection.transitionMilliseconds = 200;
        Hr(effects->SelectEffect(&selection, &serial), "rapid selection");
        auto expected = g.Send(i);
        Compare(expected, g.audio->pin.observations.back());
    }
    Wait([&] { return EffectStatus(effects.Get()).completedSerial == serial; }, 5000,
         "latest selection wins");
    status = EffectStatus(effects.Get());
    Check(status.seed == 1031 && status.activeId == 1, "latest request retained");
    const auto after = Status(g.control.Get());
    Check(after.width == before.width && after.height == before.height &&
              after.fpsNumerator == before.fpsNumerator && !(after.flags & ZP_STATUS_RECONNECT_REQUIRED),
          "selection preserves negotiated output");
    if (faults) {
        std::uint64_t afterEpoch = 0;
        Hr(testing->ProbeTiming(&time, &endpoint, &afterEpoch), "selection epoch after");
        Check(epoch == afterEpoch, "effect selection does not reset audio epoch");
        Hr(testing->InjectFault(6), "preparation failure seam");
        selection.seed = 555;
        Hr(effects->SelectEffect(&selection, &serial), "failing selection");
        Wait([&] { return EffectStatus(effects.Get()).completedSerial == serial; }, 5000,
             "failed selection completes diagnostically");
        Check(EffectStatus(effects.Get()).lastResult == E_OUTOFMEMORY &&
                  EffectStatus(effects.Get()).activeId == 1,
              "preparation failure retains healthy effect");
        auto expected = g.Send(99);
        Compare(expected, g.audio->pin.observations.back());
        Check(Status(g.control.Get()).lastVideoResult == S_OK, "effect failure isolated from transport");
    }
    ZPEffectParameterValue values[8]{};
    std::uint64_t revision = 0;
    Hr(effects->GetParameters(1, &revision, values, 8, &required), "current parameters");
    ZPEffectParameterBatch batch{sizeof(batch), 1, 1, 1, revision, {}};
    values[0].value = .75f;
    Hr(effects->SetParameters(&batch, values, &serial), "continuous parameter control");
    Check(effects->SetParameters(&batch, values, &serial) == ZP_E_EFFECT_STALE, "stale host update rejected");
    g.video->pin.ribbonImage = false;
    unsigned packet = 200;
    for (unsigned index = 1; index < catalog.count; ++index) {
        Hr(effects->GetEffect(index, &info, name, 128, &required), "enumerated native metadata");
        const unsigned id = info.id;
        selection.effectId = id;
        selection.quality = 0;
        selection.transitionMilliseconds = 50;
        Hr(effects->SelectEffect(&selection, &serial), "running native selection");
        Wait(
            [&] {
                auto expected = g.Send(packet++);
                Compare(expected, g.audio->pin.observations.back());
                return EffectStatus(effects.Get()).completedSerial == serial;
            },
            8000, "pilot activates while audio is unchanged");
        Check(EffectStatus(effects.Get()).activeId == id, "native graph active identity");
    }
    if (faults) {
        Hr(testing->InjectFault(1), "native CPU fallback seam");
        Wait([&] { return (EffectStatus(effects.Get()).flags & ZP_EFFECT_CPU_FALLBACK) != 0; }, 4000,
             "native request reports CPU fallback");
        status = EffectStatus(effects.Get());
        Check(status.requestedId == selection.effectId && status.activeId == 1 && status.effectiveQuality == 0,
              "CPU fallback keeps requested identity and reports actual ribbon");
        auto expected = g.Send(packet++);
        Compare(expected, g.audio->pin.observations.back());
        Hr(g.media->Stop(), "CPU fallback stop");
        Hr(g.media->Run(), "fresh native session");
        Wait(
            [&] {
                return EffectStatus(effects.Get()).activeId == selection.effectId &&
                       !(EffectStatus(effects.Get()).flags & ZP_EFFECT_CPU_FALLBACK);
            },
            5000, "fresh session restores native request");
        Hr(testing->InjectFault(5), "native worker exception seam");
        Wait([&] { return (EffectStatus(effects.Get()).flags & ZP_EFFECT_INACTIVE) != 0; }, 4000,
             "failed render worker reports inactive effect");
        Check(EffectStatus(effects.Get()).activeId == 0 && EffectStatus(effects.Get()).requestedId == selection.effectId,
              "worker exit clears actual effect and retains request");
        expected = g.Send(packet++);
        Compare(expected, g.audio->pin.observations.back());
    }
    Hr(g.media->Stop(), "effect Stop");
    Check(EffectStatus(effects.Get()).activeId == 0, "stopped effect status inactive");
}

void EffectSeekTest(Loaded& loaded) {
    Graph g(loaded, true, false, true, false, 160, 90);
    g.video->pin.ribbonImage = false;
    g.video->pin.requireOpArt = true;
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "seek effect interface");
    ZPEffectSelection selection{sizeof(selection), 1, 1113, 0, 1500,
                               ZP_EFFECT_SEED_EXPLICIT, {}, 731, ZP_EFFECT_ANY_REVISION};
    std::uint64_t serial = 0;
    Hr(effects->SelectEffect(&selection, &serial), "preselect optical relief");
    ZPEffectParameterBatch paletteBatch{sizeof(paletteBatch), 1, 1113, 1, serial, {}};
    ZPEffectParameterValue paletteValue{4, 0, 2, 0};
    Hr(effects->SetParameters(&paletteBatch, &paletteValue, &serial), "nondefault palette before playback");
    Hr(g.media->Run(), "selected scene startup");
    const auto waitSelected = [&](int frames, int segments) {
        Wait([&] {
            const auto status = EffectStatus(effects.Get());
            Check(status.activeId == 0 || status.activeId == 1113, "seek never reports bootstrap ribbon active");
            return g.video->pin.count > frames && g.video->pin.segmentCount > segments &&
                   status.activeId == 1113;
        }, 5000, "selected scene after worker restart");
        const auto status = EffectStatus(effects.Get());
        Check(status.requestedSerial == serial && status.completedSerial == serial &&
                  status.seed == 731 && status.transitionMode == 0,
              "seek preserves selection/seed and suppresses bootstrap fade");
        ZPEffectParameterValue values[8]{};
        std::uint64_t revision = 0;
        std::uint32_t count = 0;
        Hr(effects->GetParameters(1113, &revision, values, 8, &count), "parameters after seek");
        bool paletteRetained = false;
        for (unsigned i = 0; i < count; ++i)
            paletteRetained |= values[i].id == 4 && values[i].value == 2;
        Check(paletteRetained && revision == serial, "seek preserves nondefault palette and parameter revision");
        Check(g.video->pin.nonOpArtFrames == 0, "every delivered frame uses optical relief, never default ribbon");
    };
    waitSelected(2, 0);
    for (unsigned i = 0; i < 3; ++i) {
        if (i == 2)
            Hr(g.media->Pause(), "paused seek");
        const auto frames = g.video->pin.count.load();
        const auto segments = g.video->pin.segmentCount.load();
        Hr(g.source->pin.DeliverBeginFlush(), "effect seek flush");
        Hr(g.source->pin.DeliverEndFlush(), "effect seek end flush");
        Hr(g.source->pin.DeliverNewSegment((i + 1) * 60000000ll, MAXLONGLONG, 1), "effect seek segment");
        const auto expected = g.Send(i);
        Compare(expected, g.audio->pin.observations.back());
        waitSelected(frames, segments);
    }
    Hr(g.media->Stop(), "seek scene stop");
    const auto frames = g.video->pin.count.load();
    const auto segments = g.video->pin.segmentCount.load();
    Hr(g.media->Run(), "selected scene restart");
    waitSelected(frames, segments);
    Hr(g.media->Stop(), "seek scene final stop");
    // A new media file normally creates a completely new filter instance.
    selection.effectId = 1031; // A real ID retired from the previous catalog.
    Check(effects->SelectEffect(&selection, &serial) == ZP_E_EFFECT_NOT_AVAILABLE,
          "unavailable effect cannot replace the remembered selection");
    Graph next(loaded, true, false, true, false, 160, 90);
    next.video->pin.ribbonImage = false;
    next.video->pin.requireOpArt = true;
    ComPtr<IZPAudVizEffects> nextEffects;
    Hr(next.filter.As(&nextEffects), "new media effect interface");
    Check(EffectStatus(nextEffects.Get()).requestedId == 1113, "new media restores effect ID");
    Hr(next.media->Run(), "new media Run");
    Wait([&] { return next.video->pin.count >= 3; }, 5000, "new media frames");
    Check(EffectStatus(nextEffects.Get()).activeId == 1113 && next.video->pin.nonOpArtFrames == 0,
          "new graph displays the remembered effect from its first frame");
    Hr(next.media->Stop(), "new media Stop");
}
