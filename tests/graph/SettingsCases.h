ZPSettingsSnapshot ReadSaved(IZPAudVizSettings* settings, unsigned id = 0) {
    ZPSettingsSnapshot snapshot{sizeof(snapshot), 1};
    Hr(settings->ReadSettings(id, &snapshot), "read preferences");
    return snapshot;
}
void LegacySettingsTest(Loaded& loaded) {
    constexpr wchar_t key[] = L"Software\\Inmatrix\\ZPAudViz";
    const unsigned startup = 1033;
    const unsigned legacyOutput[] = {3840, 2160, 24000, 1001, 1440};
    const auto write = [&](const wchar_t* name, DWORD type, const void* value, DWORD size) {
        Hr(HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, key, name, type, value, size)),
           "seed old profile");
    };
    write(L"LastEffectId", REG_DWORD, &startup, sizeof(startup));
    write(L"OutputDefaultsV1", REG_BINARY, legacyOutput, sizeof(legacyOutput));
    zp::effects::Tuning old{1, 2, 1};
    old.controls[0] = {1, 1.5f};
    write(L"EffectTuningV1-00000001", REG_BINARY, &old, sizeof(old));
    auto instance = loaded.Create();
    ComPtr<IZPAudVizSettings> editor;
    Hr(instance.As(&editor), "editor over old profile");
    auto initial = ReadSaved(editor.Get(), 1);
    Check(initial.startupId == startup && initial.quality == 2 && initial.values[0].id == 1 &&
              initial.values[0].value == 1.5f && initial.fpsNumerator == 24000 &&
              initial.fpsDenominator == 1001,
          "old selection, tuning and V1 output restored");
    const unsigned newerOutput[] = {60000, 1001, 2160};
    write(L"OutputDefaultsV2", REG_BINARY, newerOutput, sizeof(newerOutput));
    initial = ReadSaved(editor.Get(), 1);
    Check(initial.fpsNumerator == 60000 && initial.resolutionLimit == 2160, "V2 output wins over V1");
    ZPSettingsEdit edit{ZP_SETTINGS_PARAMETER, 1, initial.values[2].id, 0, 0, 2};
    ZPSettingsResult result{sizeof(result), 1};
    Hr(editor->CommitSettings(initial.revision, 1, &edit, &result),
       "first atomic write migrates existing tuning");
    initial = ReadSaved(editor.Get(), 1);
    Check(initial.values[2].value == 2 && initial.values[0].value == 1.5f && initial.quality == 2 &&
              initial.startupId == startup && initial.fpsNumerator == 60000,
          "unrelated legacy fields preserved");
}

void SettingsTest(Loaded& loaded) {
    auto stopped = loaded.Create();
    ComPtr<IZPAudVizSettings> editor, live;
    Hr(stopped.As(&editor), "settings QI on disconnected filter");
    Graph g(loaded, false);
    Hr(g.filter.As(&live), "graph settings");
    ComPtr<IZPAudVizViewport> viewport;
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&viewport), "graph viewport");
    Hr(g.filter.As(&effects), "graph effects");
    Hr(viewport->SetViewportSize(384, 216), "host viewport");
    g.video = new Sink(true);
    g.videoRef = g.video;
    g.video->pin.ribbonImage = false;
    Hr(g.graph->AddFilter(g.videoRef.Get(), L"RGB collector"), "add collector");
    Hr(g.graph->ConnectDirect(g.videoPin.Get(), &g.video->pin, nullptr), "connect visual output");
    Hr(g.media->Run(), "run muted");
    const auto first = ReadSaved(editor.Get());
    const auto other = ReadSaved(editor.Get(), 1033);
    Check(first.revision == other.revision && first.startupId == 1 && other.effectId == 1033 &&
              other.flags == ZP_SETTINGS_QUALITY_EDITABLE && EffectStatus(effects.Get()).requestedId == 1,
          "browse without activating");
    const auto milk = ReadSaved(editor.Get(), 0xd04d0001u);
    Check(!milk.flags && milk.count == 1, "projectM control capabilities");
    ZPSettingsResult result{sizeof(result), 1};
    ZPSettingsEdit invalid[] = {{ZP_SETTINGS_LIMIT, 0, 0, 2160}, {ZP_SETTINGS_QUALITY, milk.effectId, 0, 2}};
    Check(editor->CommitSettings(first.revision, 2, invalid, &result) == E_INVALIDARG &&
              ReadSaved(editor.Get()).resolutionLimit == first.resolutionLimit,
          "all-or-nothing invalid draft");
    invalid[1] = {ZP_SETTINGS_STARTUP, 0xf1234567};
    Check(editor->CommitSettings(first.revision, 2, invalid, &result) == ZP_E_EFFECT_NOT_AVAILABLE,
          "missing effect");
    ZPEffectSelection selection{sizeof(selection),     1, 1033, 2, 0, ZP_EFFECT_SEED_EXPLICIT, {}, 789,
                                ZP_EFFECT_ANY_REVISION};
    uint64_t serial{};
    Hr(effects->SelectEffect(&selection, &serial), "host selection changes remembered startup");
    auto saved = ReadSaved(editor.Get());
    Check(saved.startupId == 1033 && saved.revision > first.revision,
          "host selection participates in revision");
    ZPSettingsEdit limit{ZP_SETTINGS_LIMIT, 0, 0, 2160};
    Check(editor->CommitSettings(first.revision, 1, &limit, &result) == ZP_E_EFFECT_STALE &&
              result.revision == saved.revision,
          "old draft conflicts");
    Hr(editor->CommitSettings(saved.revision, 1, &limit, &result), "commit limit");
    Check(result.flags == ZP_SETTINGS_LIMIT, "limit change descriptor");
    Hr(live->RefreshSettings(&result), "live limit refresh");
    Wait([&] { return Status(g.control.Get()).resolutionLimit == 2160; }, 5000, "limit resize settles");
    const auto tuned = EffectStatus(effects.Get());
    Check(tuned.requestedId == 1033 && tuned.requestedSerial == serial && tuned.seed == 789 &&
              tuned.requestedQuality == 2 && Status(g.control.Get()).width == 384 &&
              Status(g.control.Get()).height == 216,
          "transient effect and physical viewport survive");
    Check(live->RefreshSettings(&result) == S_FALSE && !result.flags, "idempotent");
    auto before = ReadSaved(editor.Get());
    ZPSettingsEdit mixed[] = {{ZP_SETTINGS_STARTUP, 1},
                              {ZP_SETTINGS_PARAMETER, 1, first.values[0].id, 0, 0, 1.5f},
                              {ZP_SETTINGS_QUALITY, 1, 0, 2},
                              {ZP_SETTINGS_RATE, 0, 0, 30000, 1001}};
    Hr(editor->CommitSettings(before.revision, 4, mixed, &result), "commit selected controls and rate");
    const auto revision = result.revision;
    Check(result.effectId == 1 && result.flags == (1 | 4 | 8 | 16), "atomic change result");
    Check(editor->CommitSettings(revision, 4, mixed, &result) == S_FALSE && result.revision == revision,
          "repeated identical commit");
    Check(live->RefreshSettings(&result) == ZP_S_RECONNECT_REQUIRED && (result.flags & ZP_SETTINGS_RECONNECT),
          "connected rate pending");
    Wait([&] { return EffectStatus(effects.Get()).activeId == 1; }, 5000, "switch at render boundary");
    auto applied = EffectStatus(effects.Get());
    Check(live->RefreshSettings(&result) == ZP_S_RECONNECT_REQUIRED &&
              result.flags == ZP_SETTINGS_RECONNECT &&
              EffectStatus(effects.Get()).requestedSerial == applied.requestedSerial &&
              Status(g.control.Get()).fpsNumerator == 60,
          "repeated refresh retains negotiated rate");
    Hr(g.media->Stop(), "stop after refresh");
    Hr(g.videoPin->Disconnect(), "apply pending cadence");
    Hr(g.video->pin.Disconnect(), "disconnect sink");
    auto status = Status(g.control.Get());
    Check(status.fpsNumerator == 30000 && status.fpsDenominator == 1001 && status.width == 384,
          "reconnect cadence");
    auto fresh = loaded.Create();
    ComPtr<IZPAudVizControl> freshControl;
    Hr(fresh.As(&freshControl), "fresh graph");
    auto host = ZPAudVizDefaultConfiguration();
    host.width = 777;
    host.height = 333;
    Hr(freshControl->SetConfiguration(&host), "host's initial monitor information");
    status = Status(freshControl.Get());
    Check(status.fpsDenominator == 1001 && status.resolutionLimit == 2160 && status.width == 777,
          "new graph saved preferences");
    auto initialViewport = loaded.Create();
    ComPtr<IZPAudVizViewport> placement;
    ComPtr<IZPAudVizControl> initialControl;
    Hr(initialViewport.As(&placement), "initial viewport interface");
    Hr(initialViewport.As(&initialControl), "initial control");
    Hr(placement->SetViewportSize(641, 359), "viewport before monitor configuration");
    Hr(initialControl->SetConfiguration(&host), "monitor and seed after viewport");
    status = Status(initialControl.Get());
    Check(status.width == 641 && status.height == 359 && status.resolutionLimit == 2160 &&
              status.fpsNumerator == 30000 && status.fpsDenominator == 1001,
          "viewport-first startup retains saved preferences");
    // An unreadable snapshot must not be replaced with defaults by a subsequent writer.
    const DWORD broken = 17;
    Hr(HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Inmatrix\\ZPAudViz", L"SettingsV1",
                                          REG_DWORD, &broken, sizeof(broken))),
       "simulate damaged preferences inside fixture");
    Check(editor->CommitSettings(revision, 1, &limit, &result) == ZP_E_SETTINGS_STORAGE,
          "distinct storage failure");
    DWORD stillBroken{}, bytes = sizeof(stillBroken);
    Hr(HRESULT_FROM_WIN32(RegGetValueW(HKEY_CURRENT_USER, L"Software\\Inmatrix\\ZPAudViz", L"SettingsV1",
                                       RRF_RT_REG_DWORD, nullptr, &stillBroken, &bytes)),
       "read original bytes after failure");
    Check(stillBroken == broken, "failed commit preserved stored bytes");
}

// The test parent owns the volatile profile and deletes it after the child exits.
void SettingsPeer(Loaded& loaded, unsigned parentPid) {
    const auto path = L"Software\\ZPAudVizOrientationTest-" + std::to_wstring(parentPid);
    HKEY profile{};
    Hr(HRESULT_FROM_WIN32(RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_ALL_ACCESS, &profile)),
       "open shared fixture");
    Hr(HRESULT_FROM_WIN32(RegOverridePredefKey(HKEY_CURRENT_USER, profile)), "attach shared fixture");
    {
        auto filter = loaded.Create();
        ComPtr<IZPAudVizSettings> editor;
        Hr(filter.As(&editor), "peer editor");
        const auto before = ReadSaved(editor.Get());
        Check(before.fpsNumerator == 24000 && before.fpsDenominator == 1001, "other architecture read back");
        Check(before.quality == 2 && before.values[2].value == 1,
              "other architecture reads palette and quality");
        ZPSettingsEdit edits[] = {{ZP_SETTINGS_RATE, 0, 0, 60000, 1001},
                                  {ZP_SETTINGS_PARAMETER, before.effectId, before.values[2].id, 0, 0, 2}};

        ZPSettingsResult result{sizeof(result), 1};
        Hr(editor->CommitSettings(before.revision, 2, edits, &result), "other architecture commits");
    }
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(profile);
}
void CrossSettings(Loaded& loaded, const std::filesystem::path& peer) {
    auto filter = loaded.Create();
    ComPtr<IZPAudVizSettings> editor;
    Hr(filter.As(&editor), "parent editor");
    auto snapshot = ReadSaved(editor.Get());
    ZPSettingsEdit edit{ZP_SETTINGS_RATE, 0, 0, 24000, 1001};
    ZPSettingsResult result{sizeof(result), 1};
    ZPSettingsEdit edits[] = {edit,
                              {ZP_SETTINGS_QUALITY, snapshot.effectId, 0, 2},
                              {ZP_SETTINGS_PARAMETER, snapshot.effectId, snapshot.values[2].id, 0, 0, 1}};
    Hr(editor->CommitSettings(snapshot.revision, 3, edits, &result), "parent commits");
    const auto draft = result.revision;
    const auto exe = (peer / L"audviz_tests.exe").wstring();
    std::wstring command = L"\"" + exe + L"\" \"" + (peer / L"ZPAudViz.dll").wstring() +
                           L"\" settings-peer " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    Check(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                         nullptr, &si, &pi),
          "start opposite architecture");
    CloseHandle(pi.hThread);
    DWORD exitCode{};
    const auto wait = WaitForSingleObject(pi.hProcess, 30000);
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    Check(wait == WAIT_OBJECT_0 && exitCode == 0, "peer finished");
    Check(editor->CommitSettings(draft, 1, &edit, &result) == ZP_E_EFFECT_STALE, "cross-process stale draft");
    snapshot = ReadSaved(editor.Get());
    Check(snapshot.revision == result.revision && snapshot.fpsNumerator == 60000 &&
              snapshot.fpsDenominator == 1001 && snapshot.values[2].value == 2,
          "peer commit visible in original process");
}
