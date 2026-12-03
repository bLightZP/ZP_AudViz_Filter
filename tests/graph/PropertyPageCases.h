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

void PropertyPageTest(Loaded& loaded) {
    // Exercise COM installation in the harness's private HKCU only.
    // Existing volatile parent keys require all child keys to be volatile.
    constexpr wchar_t server[] = L"Software\\Classes\\CLSID\\{78309286-3529-4658-8127-773263B316C1}\\InprocServer32";
    HKEY key;
    Hr(HRESULT_FROM_WIN32(RegCreateKeyExW(HKEY_CURRENT_USER, server, 0, nullptr, REG_OPTION_VOLATILE,
           KEY_ALL_ACCESS, nullptr, &key, nullptr)), "private property page registration");
    RegCloseKey(key);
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
    Hr(unreg(), "unregister page");
    Hr(unreg(), "idempotent unregistration");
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
    auto edit = [&](int id, const wchar_t* value) {
        Check(SetDlgItemTextW(dialog, id, value) != FALSE, "edit control");
    };
    auto choose = [&](int id, int index) {
        Check(SendDlgItemMessageW(dialog, id, CB_SETCURSEL, index, 0) == index, "select choice");
        SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), reinterpret_cast<LPARAM>(GetDlgItem(dialog,id)));
    };
    Check(page->IsPageDirty() == S_FALSE, "initially clean");
    const auto initial = EffectStatus(effects.Get());
    choose(IDC_QUALITY, ZP_EFFECT_HIGH);
    edit(IDC_WIDTH, L"0");
    Check(site.flags == PROPPAGESTATUS_DIRTY && page->Apply() == E_INVALIDARG &&
          EffectStatus(effects.Get()).revision == initial.revision, "invalid batch never partially changes filter");
    Hr(page->Deactivate(), "dismiss draft");
    Hr(page->SetObjects(0, nullptr), "cancel changes");
    Hr(page->SetObjects(1, &object), "reconnect page");
    dialog = activate();
    Check(page->IsPageDirty() == S_FALSE && GetDlgItemInt(dialog, IDC_WIDTH, nullptr, FALSE) == 320,
          "Cancel preserved output");
    choose(IDC_QUALITY, ZP_EFFECT_HIGH);
    edit(IDC_VALUE, L"1.5");
    edit(IDC_WIDTH, L"3840");
    edit(IDC_HEIGHT, L"2160");
    choose(IDC_LIMIT, 1);
    choose(IDC_RATE, 8); // 60000/1001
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
    Check(status.width == 3840 && status.height == 2160 && status.fpsNumerator == 60000 &&
          status.fpsDenominator == 1001, "pending size, cap and fractional rate");
    {
        auto next = loaded.Create();
        ComPtr<IZPAudVizControl> control;
        Hr(next.As(&control), "new instance settings");
        const auto saved = Status(control.Get());
        Check(saved.width == 3840 && saved.fpsDenominator == 1001, "automatic startup defaults restored");
        auto startup = ZPAudVizDefaultConfiguration();
        startup.seed = 37;
        Hr(control->SetConfiguration(&startup), "host supplies monitor and viewport on graph creation");
        ComPtr<IZPAudVizEffects> nextEffects;
        Hr(next.As(&nextEffects), "new effect state");
        const auto nextStatus = EffectStatus(nextEffects.Get());
        auto negotiated = Status(control.Get());
        Check(negotiated.width == 3840 && negotiated.height == 2160 && negotiated.fpsNumerator == 60000 &&
              negotiated.fpsDenominator == 1001 && nextStatus.seed == 37 &&
              nextStatus.requestedQuality == ZP_EFFECT_HIGH && nextStatus.revision == 0,
              "new track retains output and quality through host startup");
        Hr(control->SetConfiguration(&startup), "explicit subsequent reconfiguration");
        Check(Status(control.Get()).width == startup.width, "later host changes still work");
    }
    dialog = activate();
    choose(IDC_PARAMETER, 2);
    choose(IDC_PALETTE, 1);
    Hr(page->Apply(), "apply named palette");
    Hr(effects->GetParameters(ZP_EFFECT_RIBBON, &revision, values, _countof(values), &count), "palette value");
    Check(values[2].value == 1 && values[0].value == 1.5f, "palette preserves tuning");
    choose(IDC_EFFECT, 1);
    Hr(page->Apply(), "select installed effect");
    Check(EffectStatus(effects.Get()).requestedId != ZP_EFFECT_RIBBON, "installed catalog selection");
    choose(IDC_EFFECT, 0);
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
    edit(IDC_WIDTH, L"1000");
    auto host = ZPAudVizDefaultConfiguration();
    host.width = 5000;
    host.height = 2800;
    host.seed = 57;
    Hr(g.control->SetConfiguration(&host), "concurrent host edit");
    Check(page->Apply() == ZP_E_EFFECT_STALE && GetDlgItemInt(dialog, IDC_WIDTH, nullptr, FALSE) == 5000,
          "reload uncapped host request after stale edit");
    choose(IDC_LIMIT, 1);
    Hr(page->Apply(), "raise cap without shrinking the requested monitor size");
    Check(Status(g.control.Get()).width == 3840 && EffectStatus(effects.Get()).seed == 57,
          "uncapped source dimensions and host seed preserved");
    Hr(page->Deactivate(), "deactivate");
    Hr(page->SetObjects(0, nullptr), "disconnect");
    Hr(page->SetPageSite(nullptr), "detach site");
    DestroyWindow(parent);
}
