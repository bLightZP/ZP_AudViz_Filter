class PageSite final : public IPropertyPageSite {
    ULONG refs_ = 1;
public:
    DWORD flags = 0;
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IPropertyPageSite) return E_NOINTERFACE;
        *out = static_cast<IPropertyPageSite*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { return --refs_; }
    STDMETHODIMP OnStatusChange(DWORD value) override { flags = value; return S_OK; }
    STDMETHODIMP GetLocaleID(LCID* id) override { *id = GetUserDefaultLCID(); return S_OK; }
    STDMETHODIMP GetPageContainer(IUnknown**) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAccelerator(MSG*) override { return S_FALSE; }
};

// Route HKCR to the installer's disposable Classes tree in this process only.
void RegistrationCatalogTest(Loaded& loaded, const wchar_t* fixture, const wchar_t* manifest) {
    HKEY classes{};
    Hr(HRESULT_FROM_WIN32(RegOpenKeyExW(HKEY_CURRENT_USER, fixture, 0, KEY_READ, &classes)), "open private Classes root");
    struct Restore {
        HKEY key;
        ~Restore() { RegOverridePredefKey(HKEY_CLASSES_ROOT, nullptr); RegCloseKey(key); }
    } restore{classes};
    // COM class activation can consult RPCSS outside the redirected registry.
    // Isolate activation using the two class mappings read back from the test installation.
    ACTCTXW context{sizeof(context)};
    context.lpSource = manifest;
    HANDLE activation = CreateActCtxW(&context);
    Check(activation != INVALID_HANDLE_VALUE, "isolated installed class mappings");
    struct Activation {
        HANDLE handle;
        ULONG_PTR cookie{};
        ~Activation() { if (cookie) DeactivateActCtx(0, cookie); ReleaseActCtx(handle); }
    } active{activation};
    Check(ActivateActCtx(activation, &active.cookie) != FALSE, "activate private class mappings");
    ComPtr<ICreateDevEnum> devices;
    Hr(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices)), "system device enumerator");
    Hr(HRESULT_FROM_WIN32(RegOverridePredefKey(HKEY_CLASSES_ROOT, classes)), "isolate DirectShow categories");
    ComPtr<IEnumMoniker> rows;
    Check(devices->CreateClassEnumerator(CLSID_LegacyAmFilterCategory, &rows, 0) == S_OK, "DirectShow Filters enumeration");
    unsigned matches = 0;
    ComPtr<IMoniker> item;
    while (rows->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        ComPtr<IPropertyBag> properties;
        Hr(item->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&properties)), "read DirectShow moniker");
        VARIANT id{};
        const HRESULT hr = properties->Read(L"CLSID", &id, nullptr);
        CLSID clsid{};
        const bool ours = SUCCEEDED(hr) && id.vt == VT_BSTR && SUCCEEDED(CLSIDFromString(id.bstrVal, &clsid)) && clsid == CLSID_ZPAudViz;
        VariantClear(&id);
        if (!ours) continue;
        VARIANT name{};
        Hr(properties->Read(L"FriendlyName", &name, nullptr), "moniker friendly name");
        const bool named = name.vt == VT_BSTR && wcscmp(name.bstrVal, L"ZP AudViz") == 0;
        VariantClear(&name);
        Check(named, "filter is listed by name");
        ComPtr<IBaseFilter> filter;
        Hr(item->BindToObject(nullptr, nullptr, IID_PPV_ARGS(&filter)), "activate enumerated filter");
        ComPtr<ISpecifyPropertyPages> pages;
        Hr(filter.As(&pages), "filter property pages");
        CAUUID list{};
        Hr(pages->GetPages(&list), "property page CLSID");
        const bool correct = list.cElems == 1 && list.pElems[0] == CLSID_ZPAudVizPropertyPage;
        CoTaskMemFree(list.pElems);
        Check(correct, "expected page class");
        ComPtr<IPropertyPage> page;
        Hr(CoCreateInstance(CLSID_ZPAudVizPropertyPage, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&page)), "activate registered page");
        for (IUnknown* object : {static_cast<IUnknown*>(filter.Get()), static_cast<IUnknown*>(page.Get())}) {
            HMODULE server{};
            const auto method = (*reinterpret_cast<void***>(object))[0];
            Check(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                  reinterpret_cast<LPCWSTR>(method), &server) && server == loaded.module, "COM activation resolved the fixture DLL");
        }
        ++matches;
    }
    Check(matches == 1, "one AudViz filter moniker");
}

void PropertyPageTest(Loaded& loaded) {
    // Exercise COM installation in the harness's private HKCU only.
    // Existing volatile parent keys require all child keys to be volatile.
    constexpr wchar_t server[] = L"Software\\Classes\\CLSID\\{78309286-3529-4658-8127-773263B316C1}\\InprocServer32";
    HKEY key;
    for (const auto* subkey : {static_cast<const wchar_t*>(server),
         L"Software\\Classes\\CLSID\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}\\InprocServer32",
         L"Software\\Classes\\CLSID\\{083863F1-70DE-11D0-BD40-00A0C911CE86}\\Instance\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}"}) {
        Hr(HRESULT_FROM_WIN32(RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, nullptr, REG_OPTION_VOLATILE,
               KEY_ALL_ACCESS, nullptr, &key, nullptr)), "private registration keys");
        RegCloseKey(key);
    }
    auto reg = reinterpret_cast<HRESULT(WINAPI*)()>(GetProcAddress(loaded.module, "DllRegisterServer"));
    auto unreg = reinterpret_cast<HRESULT(WINAPI*)()>(GetProcAddress(loaded.module, "DllUnregisterServer"));
    Check(reg && unreg, "installer entry points");
    Hr(reg(), "register page");
    wchar_t registered[MAX_PATH], module[MAX_PATH];
    GetModuleFileNameW(loaded.module, module, _countof(module));
    DWORD bytes = sizeof(registered);
    Hr(HRESULT_FROM_WIN32(RegGetValueW(HKEY_CURRENT_USER, server, nullptr, RRF_RT_REG_SZ, nullptr,
                                       registered, &bytes)), "registered page path");
    Check(!_wcsicmp(registered, module), "registered matching DLL");
    constexpr wchar_t instance[] = L"Software\\Classes\\CLSID\\{083863F1-70DE-11D0-BD40-00A0C911CE86}\\Instance\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}";
    constexpr wchar_t filterServer[] = L"Software\\Classes\\CLSID\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}\\InprocServer32";
    bytes = sizeof(registered);
    Hr(HRESULT_FROM_WIN32(RegGetValueW(HKEY_CURRENT_USER, filterServer, nullptr, RRF_RT_REG_SZ, nullptr,
                                      registered, &bytes)), "manual filter registration");
    Check(!_wcsicmp(registered, module), "matching filter path");
    bytes = 0;
    Hr(HRESULT_FROM_WIN32(RegGetValueW(HKEY_CURRENT_USER, instance, L"FilterData", RRF_RT_REG_BINARY, nullptr,
                                      nullptr, &bytes)), "manual Filter Mapper registration");
    Check(bytes > 12, "serialized pin types");
    Hr(unreg(), "unregister page");
    Hr(unreg(), "idempotent unregistration");
    Check(RegOpenKeyExW(HKEY_CURRENT_USER, instance, 0, KEY_READ, &key) == ERROR_FILE_NOT_FOUND, "removed filter moniker");
    Check(RegOpenKeyExW(HKEY_CURRENT_USER, server, 0, KEY_READ, &key) == ERROR_FILE_NOT_FOUND, "removed page registration");

    PageSite site;
    Graph g(loaded, true);
    ComPtr<IZPAudVizEffects> effects;
    Hr(g.filter.As(&effects), "effects");
    ComPtr<ISpecifyPropertyPages> pages;
    Hr(g.filter.As(&pages), "standard page enumeration");
    CAUUID ids{};
    Hr(pages->GetPages(&ids), "page list");
    Check(ids.cElems == 1 && ids.pElems[0] == CLSID_ZPAudVizPropertyPage, "one settings page");
    const CLSID clsid = ids.pElems[0];
    CoTaskMemFree(ids.pElems);
    ComPtr<zp::ISpecifyPropertyPages2> direct;
    Hr(g.filter.As(&direct), "registration-free page provider");
    ComPtr<IPropertyPage> page;
    Hr(direct->CreatePage(clsid, &page), "registration-free page");
    page.Reset();
    using ClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto getClass = reinterpret_cast<ClassObject>(GetProcAddress(loaded.module, "DllGetClassObject"));
    ComPtr<IClassFactory> factory;
    Hr(getClass(clsid, IID_PPV_ARGS(&factory)), "page class factory");
    Hr(factory->CreateInstance(nullptr, IID_PPV_ARGS(&page)), "standard property page");
    Hr(page->SetPageSite(&site), "page site");
    IUnknown* object = g.filter.Get();
    Hr(page->SetObjects(1, &object), "connect page to live filter");
    PROPPAGEINFO info{};
    Hr(page->GetPageInfo(&info), "dialog metrics");
    Check(info.pszTitle && info.size.cx > 200 && info.size.cy > 100, "title and preferred size");
    CoTaskMemFree(info.pszTitle);
    RECT rect{0, 0, info.size.cx, info.size.cy};
    HWND parent = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, rect.right, rect.bottom,
                                  nullptr, nullptr, nullptr, nullptr);
    Check(parent != nullptr, "hidden property frame");
    auto activate = [&] {
        Hr(page->Activate(parent, &rect, FALSE), "activate native page");
        HWND dialog = FindWindowExW(parent, nullptr, L"#32770", nullptr);
        Check(dialog && !IsWindowVisible(dialog), "page is offscreen");
        return dialog;
    };
    HWND dialog = activate();
    Check(IsDlgButtonChecked(dialog, IDC_AUTO_RESOLUTION) == BST_CHECKED, "adaptive output enabled by default");
    auto toggleResolution = [&] {
        SendDlgItemMessageW(dialog, IDC_AUTO_RESOLUTION, BM_CLICK, 0, 0);
        Check(page->IsPageDirty() == S_OK && IsDlgButtonChecked(dialog, IDC_AUTO_RESOLUTION) == BST_UNCHECKED,
              "resolution checkbox stages a change");
    };
    auto edit = [&](int id, const wchar_t* value) {
        Check(SetDlgItemTextW(dialog, id, value) != FALSE, "edit control");
    };
    auto choose = [&](int id, int index) {
        Check(SendDlgItemMessageW(dialog, id, CB_SETCURSEL, index, 0) == index, "select choice");
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), reinterpret_cast<LPARAM>(GetDlgItem(dialog,id)));
    };
    auto chooseRate = [&](const wchar_t* label) {
        const auto row = SendDlgItemMessageW(dialog, IDC_RATE, CB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(label));
        Check(row != CB_ERR, "frame rate preset label");
        choose(IDC_RATE, static_cast<int>(row));
    };
    auto checkRateText = [&](const wchar_t* expected) {
        wchar_t text[80]{};
        GetDlgItemTextW(dialog, IDC_RATE, text, _countof(text));
        Check(wcscmp(text, expected) == 0, "displayed frame rate");
    };
    Check(page->IsPageDirty() == S_FALSE, "initially clean");
    toggleResolution();
    const auto initial = EffectStatus(effects.Get());
    choose(IDC_QUALITY, ZP_EFFECT_HIGH);
    edit(IDC_RATE, L"0");
    SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_RATE, CBN_EDITCHANGE), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDC_RATE)));
    Check(site.flags == PROPPAGESTATUS_DIRTY && page->Apply() == E_INVALIDARG &&
          EffectStatus(effects.Get()).revision == initial.revision, "invalid batch never partially changes filter");
    Hr(page->Deactivate(), "dismiss draft");
    Hr(page->SetObjects(0, nullptr), "cancel changes");
    Hr(page->SetObjects(1, &object), "reconnect page");
    dialog = activate();
    Check(page->IsPageDirty() == S_FALSE && Status(g.control.Get()).width == 320,
          "Cancel preserved output");
    Check(IsDlgButtonChecked(dialog, IDC_AUTO_RESOLUTION) == BST_CHECKED, "Cancel restored automatic resolution");
    toggleResolution();
    choose(IDC_QUALITY, ZP_EFFECT_HIGH);
    edit(IDC_VALUE, L"1.5");
    choose(IDC_LIMIT, 1);
    chooseRate(L"59.94");
    Hr(page->Deactivate(), "site hides dirty page before Apply");
    Hr(page->Apply(), "apply staged controls after deactivation");
    Check(page->IsPageDirty() == S_FALSE && EffectStatus(effects.Get()).requestedQuality == ZP_EFFECT_HIGH,
          "atomic effect edit");
    ZPEffectParameterValue values[zp::effects::MaxParameters]{};
    unsigned count; uint64_t revision;
    Hr(effects->GetParameters(ZP_EFFECT_RIBBON, &revision, values, _countof(values), &count), "page parameter");
    Check(values[0].value == 1.5f, "ribbon tuning");
    auto status = Status(g.control.Get());
    Check(status.width == 320 && (status.flags & ZP_STATUS_RECONNECT_REQUIRED), "connected format retained");
    Hr(g.videoPin->Disconnect(), "apply pending output");
    Hr(g.video->pin.Disconnect(), "disconnect collector");
    status = Status(g.control.Get());
    Check(status.width == 320 && status.resolutionLimit == ZP_RESOLUTION_4K && status.fpsNumerator == 60000 &&
          status.fpsDenominator == 1001, "pending size, cap and fractional rate");
    {
        auto next = loaded.Create();
        ComPtr<IZPAudVizControl> control;
        Hr(next.As(&control), "new instance settings");
        ComPtr<zp::IPageSettings> savedPage;
        Hr(next.As(&savedPage), "new page connection");
        zp::PageSettings restored{};
        Hr(savedPage->ReadPageSettings(&restored), "read new page");
        Check(!restored.autoResolution, "automatic resolution opt-out persisted");
        const auto saved = Status(control.Get());
        Check(saved.width == ZPAudVizDefaultConfiguration().width && saved.fpsDenominator == 1001, "automatic startup defaults restored");
        auto startup = ZPAudVizDefaultConfiguration();
        startup.seed = 37;
        Hr(control->SetConfiguration(&startup), "host supplies monitor and viewport on graph creation");
        ComPtr<IZPAudVizEffects> nextEffects;
        Hr(next.As(&nextEffects), "new effect state");
        const auto nextStatus = EffectStatus(nextEffects.Get());
        auto negotiated = Status(control.Get());
        Check(negotiated.width == startup.width && negotiated.height == startup.height && negotiated.fpsNumerator == 60000 &&
              negotiated.fpsDenominator == 1001 && nextStatus.seed == 37 &&
              nextStatus.requestedQuality == ZP_EFFECT_HIGH && nextStatus.revision == 0,
              "new track retains output and quality through host startup");
        Hr(control->SetConfiguration(&startup), "explicit subsequent reconfiguration");
        Check(Status(control.Get()).width == startup.width, "later host changes still work");
    }
    dialog = activate();
    checkRateText(L"59.94");
    auto checkEditor = [&](bool palette) {
        // The parent stays hidden during the test. Check each child's own visibility.
        const auto visible = [&](int id) { return (GetWindowLongPtrW(GetDlgItem(dialog, id), GWL_STYLE) & WS_VISIBLE) != 0; };
        Check(visible(IDC_VALUE) == !palette && visible(IDC_PALETTE) == palette, "only the selected value editor is visible");
        Check((GetWindowTextLengthW(GetDlgItem(dialog, IDC_RANGE)) == 0) == palette, "range hint follows the editor");
    };
    checkEditor(false);
    choose(IDC_PARAMETER, 2);
    checkEditor(true);
    choose(IDC_PALETTE, 1);
    choose(IDC_PARAMETER, 0);
    checkEditor(false);
    wchar_t numericValue[16]{};
    GetDlgItemTextW(dialog, IDC_VALUE, numericValue, _countof(numericValue));
    Check(wcscmp(numericValue, L"1.5") == 0, "switching back restores the numeric value");
    choose(IDC_PARAMETER, 2);
    checkEditor(true);
    Check(SendDlgItemMessageW(dialog, IDC_PALETTE, CB_GETCURSEL, 0, 0) == 1, "switching back restores the palette");
    Hr(page->Apply(), "apply named palette");
    checkEditor(false);
    Hr(effects->GetParameters(ZP_EFFECT_RIBBON, &revision, values, _countof(values), &count), "palette value");
    Check(values[2].value == 1 && values[0].value == 1.5f, "palette preserves tuning");
    // The shared playback order can put Stereo Ribbon anywhere in the list.
    const auto ribbonRow = SendDlgItemMessageW(dialog, IDC_EFFECT, CB_GETCURSEL, 0, 0);
    Check(ribbonRow != CB_ERR &&
          SendDlgItemMessageW(dialog, IDC_EFFECT, CB_GETITEMDATA, ribbonRow, 0) == ZP_EFFECT_RIBBON,
          "current row identifies Stereo Ribbon");
    choose(IDC_EFFECT, ribbonRow == 0 ? 1 : 0);
    Hr(page->Apply(), "select installed effect");
    Check(EffectStatus(effects.Get()).requestedId != ZP_EFFECT_RIBBON, "installed catalog selection");
    choose(IDC_EFFECT, static_cast<int>(ribbonRow));
    Hr(page->Apply(), "restore Ribbon settings after selecting another effect");
    {
        auto next = loaded.Create();
        ComPtr<IZPAudVizEffects> nextEffects;
        Hr(next.As(&nextEffects), "new track effect preferences");
        Hr(nextEffects->GetParameters(ZP_EFFECT_RIBBON, &revision, values, _countof(values), &count), "restored controls");
        Check(values[0].value == 1.5f && values[2].value == 1 &&
              EffectStatus(nextEffects.Get()).requestedQuality == ZP_EFFECT_HIGH, "tuning and palette survive track changes");
    }
    // A host edit that races this page must win intact, including hidden settings.
    chooseRate(L"30");
    auto host = ZPAudVizDefaultConfiguration();
    host.width = 5000;
    host.height = 2800;
    host.seed = 57;
    Hr(g.control->SetConfiguration(&host), "concurrent host edit");
    Check(page->Apply() == ZP_E_EFFECT_STALE && Status(g.control.Get()).fpsNumerator == host.fpsNumerator,
          "reload uncapped host request after stale edit");
    choose(IDC_LIMIT, 1);
    Hr(page->Apply(), "raise cap without shrinking the requested monitor size");
    Check(Status(g.control.Get()).width == 3840 && EffectStatus(effects.Get()).seed == 57,
          "uncapped source dimensions and host seed preserved");
    auto checkAppliedRate = [&](const wchar_t* label, unsigned numerator, unsigned denominator) {
        Hr(page->Apply(), "apply frame rate");
        const auto output = Status(g.control.Get());
        Check(output.fpsNumerator == numerator && output.fpsDenominator == denominator, "exact frame rate");
        checkRateText(label);
    };
    chooseRate(L"23.976");
    checkAppliedRate(L"23.976", 24000, 1001);
    chooseRate(L"29.97");
    checkAppliedRate(L"29.97", 30000, 1001);
    chooseRate(L"30");
    checkAppliedRate(L"30", 30, 1);
    auto typeRate = [&](const wchar_t* text) {
        edit(IDC_RATE, text);
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDC_RATE, CBN_EDITCHANGE), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDC_RATE)));
    };
    typeRate(L"60000/1001");
    checkAppliedRate(L"59.94", 60000, 1001);
    typeRate(L"2997/100");
    checkAppliedRate(L"2997/100", 2997, 100);
    auto separate = loaded.Create();
    ComPtr<IZPAudVizSettings> editor;
    Hr(separate.As(&editor), "external settings editor");
    ZPSettingsSnapshot saved{sizeof(saved),1};
    Hr(editor->ReadSettings(0,&saved), "read standalone page edits");
    Check(saved.fpsNumerator == 2997 && saved.fpsDenominator == 100 && saved.values[2].value == 1,
          "page shares exact rate and saved palette with editor");
    chooseRate(L"25");
    ZPSettingsEdit change{ZP_SETTINGS_RATE,0,0,24,1};
    ZPSettingsResult result{sizeof(result),1};
    Hr(editor->CommitSettings(saved.revision,1,&change,&result), "external commit while page dirty");
    Check(page->Apply() == ZP_E_EFFECT_STALE, "property page detects independent edit");
    checkRateText(L"24");
    Check(IsDlgButtonChecked(dialog, IDC_AUTO_RESOLUTION) == BST_UNCHECKED, "host edit preserves opt-out");
    chooseRate(L"30");
    Hr(page->Apply(),"rebase and reapply");
    Check(editor->CommitSettings(result.revision,1,&change,&result) == ZP_E_EFFECT_STALE,
          "external draft detects standalone page edit");
    Hr(page->Deactivate(), "deactivate");
    Hr(page->SetObjects(0, nullptr), "disconnect");
    Hr(page->SetPageSite(nullptr), "detach site");
    DestroyWindow(parent);
}
