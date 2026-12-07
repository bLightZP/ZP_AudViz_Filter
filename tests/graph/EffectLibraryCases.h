namespace library_test {
constexpr unsigned shader = 1729003;
unsigned removeTarget = shader;
const wchar_t* expectedLabel = L"Library test shader (HLSL)";
bool dialogPassed = false;
unsigned confirmations = 0;
bool confirmationDetailsCorrect = true;
bool movesPassed = false;
unsigned moveTarget{};
BOOL CALLBACK ReorderDialog(HWND dlg, LPARAM) {
    const auto list = GetDlgItem(dlg, IDC_LIBRARY_LIST);
    if (!list) return TRUE;
    const auto count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    auto item = [&](LRESULT i) { return static_cast<unsigned>(SendMessageW(list, LB_GETITEMDATA, i, 0)); };
    auto verify = [&](unsigned id, LRESULT row) {
        return SendMessageW(list, LB_GETCURSEL, 0, 0) == row && item(row) == id &&
            bool(IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_TOP))) == (row > 0) &&
            bool(IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_UP))) == (row > 0) &&
            bool(IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_DOWN))) == (row + 1 < count) &&
            bool(IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_BOTTOM))) == (row + 1 < count);
    };
    auto click = [&](int button) { SendDlgItemMessageW(dlg, button, BM_CLICK, 0, 0); };
    std::vector<unsigned> others;
    for (LRESULT i = 0; i < count; ++i)
        if (item(i) != moveTarget) others.push_back(item(i));
    click(IDC_LIBRARY_TOP);
    bool ok = verify(moveTarget, 0);
    click(IDC_LIBRARY_DOWN);
    ok &= verify(moveTarget, 1);
    click(IDC_LIBRARY_BOTTOM);
    ok &= verify(moveTarget, count - 1);
    click(IDC_LIBRARY_UP);
    ok &= verify(moveTarget, count - 2);
    click(IDC_LIBRARY_TOP);
    ok &= verify(moveTarget, 0);
    for (size_t i = 0; i < others.size(); ++i) ok &= others[i] == item(i + 1);
    for (LRESULT i = 0; i < count; ++i) {
        if (item(i) != ZP_EFFECT_RIBBON) continue;
        SendMessageW(list, LB_SETCURSEL, i, 0);
        SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDC_LIBRARY_LIST, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
        click(IDC_LIBRARY_BOTTOM);
        movesPassed = ok && verify(ZP_EFFECT_RIBBON, count - 1) && !IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_REMOVE));
        break;
    }
    click(IDOK);
    return FALSE;
}
VOID CALLBACK ReorderTimer(HWND, UINT, UINT_PTR, DWORD) {
    EnumThreadWindows(GetCurrentThreadId(), ReorderDialog, 0);
}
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
            SendMessageW(list, LB_GETITEMDATA, SendMessageW(list, LB_GETCURSEL, 0, 0), 0) == ZP_EFFECT_RIBBON &&
            !IsWindowEnabled(GetDlgItem(dlg, IDC_LIBRARY_REMOVE));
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
    auto catalogInfo = [&]() {
        ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
        Hr(api->GetCatalog(&catalog), "read catalog");
        return catalog;
    };
    auto rowId = [&](unsigned i) {
        ZPEffectInfo item{sizeof(item), 1};
        wchar_t name[300]; unsigned required;
        Hr(api->GetEffect(i, &item, name, _countof(name), &required), "read catalog row");
        return item.id;
    };
    auto available = [&](unsigned id) {
        const auto count = catalogInfo().count;
        for (unsigned i = 0; i < count; ++i)
            if (rowId(i) == id) return true;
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
        Check(rowId(catalogInfo().count - 1) == ZP_EFFECT_RIBBON, "shared order persists across processes");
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
    HWND parent = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, nullptr, nullptr);
    ComPtr<IZPAudVizSettings> live;
    Hr(g.filter.As(&live), "running graph settings");
    ZPSettingsResult result{sizeof(result),1};
    const auto original = catalogInfo();
    moveTarget = milk;
    const auto reorderTimer = SetTimer(nullptr, 0, 25, ReorderTimer);
    Check(reorderTimer != 0, "reorder dialog driver");
    const auto moved = live->ManageEffects(parent, milk, &result);
    KillTimer(nullptr, reorderTimer);
    Check(moved == S_OK && result.flags == ZP_SETTINGS_LIBRARY && result.effectId == milk && movesPassed,
          "move buttons preserve selection, honor boundaries and report library changes");
    const auto reordered = catalogInfo();
    Check(reordered.revision != original.revision && reordered.count == original.count &&
          rowId(0) == milk && rowId(reordered.count - 1) == ZP_EFFECT_RIBBON &&
          EffectStatus(api.Get()).activeId == milk, "catalog order changes during playback");
    Hr(remove(milk), "remove playing preset");
    waitForRibbon();
    play(shader);
    ComPtr<zp::ISpecifyPropertyPages2> direct;
    Hr(g.filter.As(&direct), "property page provider");
    ComPtr<IPropertyPage> page;
    Hr(direct->CreatePage(CLSID_ZPAudVizPropertyPage, &page), "property page");
    IUnknown* object = g.filter.Get();
    Hr(page->SetObjects(1, &object), "connect page");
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
    const auto combo = GetDlgItem(dialog, IDC_EFFECT);
    Check(SendMessageW(combo, CB_GETITEMDATA, SendMessageW(combo, CB_GETCOUNT, 0, 0) - 1, 0) == ZP_EFFECT_RIBBON,
          "property page lists effects in shared order");
    waitForRibbon();
    wchar_t rate[20]{};
    GetDlgItemTextW(dialog, IDC_RATE, rate, _countof(rate));
    Check(!wcscmp(rate, L"49") && page->IsPageDirty() == S_OK, "preserved pending edit");
    Hr(page->Apply(), "apply pending edit after active effect removed");
    Hr(page->Deactivate(), "release page");
    Hr(page->SetObjects(0, nullptr), "detach page");
    auto external = loaded.Create();
    ComPtr<IZPAudVizSettings> settings;
    Hr(external.As(&settings),"unconnected owner of manager dialog");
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
