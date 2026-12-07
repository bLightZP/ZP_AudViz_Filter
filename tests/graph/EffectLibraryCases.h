namespace library_test {
constexpr unsigned shader = 1729003;
unsigned removeTarget = shader;
const wchar_t* expectedLabel = L"Library test shader (HLSL)";
bool dialogPassed = false;
unsigned confirmations = 0;
bool confirmationDetailsCorrect = true;
BOOL CALLBACK RemoveFromDialog(HWND dlg, LPARAM) {
    if (GetDlgItem(dlg, IDC_REMOVE_NAME)) {
        wchar_t label[80]{};
        GetDlgItemTextW(dlg, IDC_REMOVE_NAME, label, _countof(label));
        const auto defaultButton = SendMessageW(dlg, DM_GETDEFID, 0, 0);
        confirmationDetailsCorrect &= (!expectedLabel || wcscmp(label, expectedLabel) == 0) &&
            HIWORD(defaultButton) == DC_HASDEFID && LOWORD(defaultButton) == IDCANCEL;
        ++confirmations;
        SendDlgItemMessageW(dlg, confirmations == 1 ? IDCANCEL : IDYES, BM_CLICK, 0, 0);
        return FALSE;
    }
    if (!IsWindowEnabled(dlg) || !GetDlgItem(dlg, IDC_LIBRARY_LIST)) return TRUE;
    const auto list = GetDlgItem(dlg, IDC_LIBRARY_LIST);
    const auto selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const auto id = static_cast<unsigned>(SendMessageW(list, LB_GETITEMDATA, selected, 0));
    if (id == removeTarget && IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_REMOVE))) {
        const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
        SendDlgItemMessageW(dlg, IDC_LIBRARY_REMOVE, BM_CLICK, 0, 0);
        const bool retained = SendMessageW(list, LB_GETCURSEL, 0, 0) == selected &&
            SendMessageW(list, LB_GETCOUNT, 0, 0) == count && IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_REMOVE));
        if (retained) SendDlgItemMessageW(dlg, IDC_LIBRARY_REMOVE, BM_CLICK, 0, 0);
        dialogPassed = retained && confirmations == 2 && confirmationDetailsCorrect &&
            SendMessageW(list, LB_GETCOUNT, 0, 0) == count - 1 &&
            SendMessageW(list, LB_GETCURSEL, 0, 0) == 0 && !IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_REMOVE));
    }
    SendDlgItemMessageW(dlg, IDOK, BM_CLICK, 0, 0);
    return FALSE;
}
VOID CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) {
    EnumThreadWindows(GetCurrentThreadId(), RemoveFromDialog, 0);
}
}
void EffectLibraryTest(Loaded& loaded, const std::wstring& mode, const std::filesystem::path& source) {
    using namespace library_test;
    wchar_t module[32768], local[32768];
    GetModuleFileNameW(loaded.module, module, _countof(module));
    GetEnvironmentVariableW(L"ProgramData", local, _countof(local));
    Check(std::filesystem::path(local) == source / L"machine", "isolated machine library required");
    const auto factory = std::filesystem::path(module).parent_path() / L"Plugins/projectM/presets/Resonant Tide.milk";
    Graph g(loaded, true, false, true, false, 160, 90);
    g.video->pin.ribbonImage = false; // The collector also receives MilkDrop and custom shader pixels.
    ComPtr<zp::IPageEffectLibrary> library;
    ComPtr<IZPAudVizEffects> api;
    Hr(g.filter.As(&library), "property page library interface");
    Hr(g.filter.As(&api), "effect API");
    auto available = [&](unsigned id) {
        ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
        Hr(api->GetCatalog(&catalog), "read catalog");
        for (unsigned i = 0; i < catalog.count; ++i) {
            ZPEffectInfo item{sizeof(item), 1};
            wchar_t name[300]; unsigned required;
            Hr(api->GetEffect(i, &item, name, _countof(name), &required), "read catalog row");
            if (item.id == id) return true;
        }
        return false;
    };
    wchar_t error[512]; unsigned id{};
    auto add = [&](const std::filesystem::path& path) {
        return library->AddLibraryEffect(path.c_str(), &id, error, _countof(error));
    };
    auto remove = [&](unsigned which) {
        return library->RemoveLibraryEffect(which, error, _countof(error));
    };
    constexpr unsigned included = 0xd04d0001u;
    const auto milkIdFile = source / L"milk-id.txt";
    if (mode == L"library-add") {
        Check(FAILED(remove(ZP_EFFECT_RIBBON)) && available(ZP_EFFECT_RIBBON), "built-in protected");
        Check(FAILED(add(source / L"bad.milk")) && error[0], "invalid preset explained");
        Check(FAILED(add(source / L"bad.hlsl")) && error[0], "missing include explained");
        Hr(add(source / L"Pulse.hlsl"), "import shader and includes");
        Check(id == shader && available(shader), "shader discovered");
        Check(FAILED(add(source / L"Pulse.hlsl")), "duplicate rejected");
        Hr(add(source / L"Personal.milk"), "import MilkDrop");
        Check(available(id), "new preset discovered");
        std::ofstream(milkIdFile) << id;
        Hr(remove(included), "hide shared preset");
        Check(!available(included) && std::filesystem::exists(factory), "sample hidden, original intact");
        return;
    }
    unsigned milk{};
    Check(bool(std::ifstream(milkIdFile) >> milk), "saved preset ID");
    if (mode == L"library-check") {
        Check(!available(shader) && !available(milk) && available(included), "persistent library after reopening");
        return;
    }
    Check(available(shader) && available(milk) && !available(included), "reopened profile");
    Hr(add(factory), "restore hidden original");
    Check(id == included && available(included), "restored original ID");
    Hr(g.media->Run(), "start silent graph");
    auto play = [&](unsigned which) {
        std::uint64_t serial{};
        ZPEffectSelection selection{sizeof(selection), 1, which, ZP_EFFECT_BALANCED, 0,
                                    ZP_EFFECT_SEED_KEEP, {}, 0, ZP_EFFECT_ANY_REVISION};
        Hr(api->SelectEffect(&selection, &serial), "select imported effect");
        Wait([&] { return EffectStatus(api.Get()).activeId == which; }, 15000, "imported effect renders");
    };
    auto waitForRibbon = [&] {
        try {
            Wait([&] { return EffectStatus(api.Get()).activeId == ZP_EFFECT_RIBBON; }, 5000, "live removal fallback");
        } catch (...) {
            const auto s = EffectStatus(api.Get());
            const auto v = Status(g.control.Get());
            std::fprintf(stderr, "requested %u active %u result %lx serial %llu/%llu video %lx flags %x frames %llu\n",
                s.requestedId, s.activeId, s.lastResult, s.completedSerial, s.requestedSerial, v.lastVideoResult, v.flags, v.delivered);
            throw;
        }
    };
    play(milk);
    Hr(remove(milk), "remove playing preset");
    waitForRibbon();
    play(shader);
    ComPtr<zp::ISpecifyPropertyPages2> direct;
    Hr(g.filter.As(&direct), "property page provider");
    ComPtr<IPropertyPage> page;
    Hr(direct->CreatePage(CLSID_ZPAudVizPropertyPage, &page), "property page");
    IUnknown* object = g.filter.Get();
    Hr(page->SetObjects(1, &object), "connect page");
    HWND parent = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, nullptr, nullptr);
    RECT bounds{0, 0, 800, 600};
    Hr(page->Activate(parent, &bounds, FALSE), "activate page");
    auto dialog = FindWindowExW(parent, nullptr, L"#32770", nullptr);
    Check(dialog && IsWindowEnabled(GetDlgItem(dialog, IDC_MANAGE_EFFECTS)), "manager button enabled");
    SetDlgItemTextW(dialog, IDC_RATE, L"49");
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_RATE, CBN_EDITCHANGE), 0);
    const auto timer = SetTimer(nullptr, 0, 20, Timer);
    Check(timer != 0, "manager dialog driver");
    SendDlgItemMessageW(dialog, IDC_MANAGE_EFFECTS, BM_CLICK, 0, 0);
    KillTimer(nullptr, timer);
    Check(dialogPassed && !available(shader), "remove button and built-in protection");
    waitForRibbon();
    wchar_t rate[20]{};
    GetDlgItemTextW(dialog, IDC_RATE, rate, _countof(rate));
    Check(!wcscmp(rate, L"49") && page->IsPageDirty() == S_OK, "preserved pending edit");
    Hr(page->Apply(), "apply pending edit after active effect removed");
    Hr(page->Deactivate(), "release page");
    Hr(page->SetObjects(0, nullptr), "detach page");
    auto external = loaded.Create();
    ComPtr<IZPAudVizSettings> settings, live;
    Hr(external.As(&settings),"unconnected owner of manager dialog");
    Hr(g.filter.As(&live),"running graph refresh");
    ZPSettingsResult result{sizeof(result),1};
    Check(settings->ManageEffects(nullptr,included,&result) == E_INVALIDARG,"owner required");
    play(included);
    removeTarget = included; expectedLabel = nullptr;
    confirmations = 0; dialogPassed = false;
    auto externalTimer = SetTimer(nullptr,0,20,Timer);
    Hr(settings->ManageEffects(parent,included,&result),"public local effect manager");
    KillTimer(nullptr,externalTimer);
    Check(dialogPassed && result.flags == ZP_SETTINGS_LIBRARY && result.effectId == ZP_EFFECT_RIBBON,
          "staged selection reconciled on close");
    Hr(live->RefreshSettings(&result),"refresh after removal in another instance");
    waitForRibbon();
    Check(result.effectId == ZP_EFFECT_RIBBON,"live graph falls back after removal");
    externalTimer = SetTimer(nullptr,0,20,Timer);
    Check(settings->ManageEffects(parent,1,&result) == S_FALSE && !result.flags,"unchanged manager");
    KillTimer(nullptr,externalTimer);
    Hr(add(factory),"restore fixture sample");
    DestroyWindow(parent);
    Hr(g.media->Stop(), "stop graph");
}
