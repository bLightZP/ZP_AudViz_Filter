#include "filter/Filter.h"
#include "filter/EffectManager.h"
#include "filter/PropertyPageIds.h"
#include <charconv>
#include <cmath>
#include <cwchar>
#include <new>

extern HINSTANCE g_hInst;
namespace zp {
STDMETHODIMP Filter::GetPages(CAUUID* pages) {
    if (!pages) return E_POINTER;
    pages->cElems = 0;
    pages->pElems = static_cast<GUID*>(CoTaskMemAlloc(sizeof(GUID)));
    if (!pages->pElems) return E_OUTOFMEMORY;
    *pages->pElems = CLSID_ZPAudVizPropertyPage;
    pages->cElems = 1;
    return S_OK;
}
STDMETHODIMP Filter::CreatePage(REFGUID clsid, IPropertyPage** page) {
    if (!page) return E_POINTER;
    *page = nullptr;
    if (clsid != CLSID_ZPAudVizPropertyPage) return CLASS_E_CLASSNOTAVAILABLE;
    return MakePropertyPage(IID_IPropertyPage, reinterpret_cast<void**>(page));
}

namespace {
using Text = std::array<wchar_t, 80>;
using Microsoft::WRL::ComPtr;

Text FormatValue(float value) noexcept {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    Text text{};
    if (result.ec == std::errc{}) std::copy(buffer, result.ptr, text.begin());
    return text;
}
bool ParseValue(const Text& text, float& value) noexcept {
    char buffer[80];
    const auto length = wcslen(text.data());
    for (size_t i = 0; i < length; ++i) {
        if (text[i] > 127) return false;
        buffer[i] = text[i] == L',' ? '.' : static_cast<char>(text[i]);
    }
    const auto result = std::from_chars(buffer, buffer + length, value);
    return result.ec == std::errc{} && result.ptr == buffer + length && std::isfinite(value);
}
bool UnsignedNumber(const wchar_t*& p, unsigned& value) noexcept {
    if (*p < L'0' || *p > L'9') return false;
    value = 0;
    do {
        const unsigned digit = *p++ - L'0';
        if (value > (UINT_MAX - digit) / 10) return false;
        value = value * 10 + digit;
    } while (*p >= L'0' && *p <= L'9');
    return value != 0;
}
struct FrameRatePreset {
    const wchar_t* label;
    unsigned numerator, denominator;
};
constexpr FrameRatePreset frameRates[] = {
    {L"23.976", 24000, 1001}, {L"24", 24, 1}, {L"25", 25, 1},
    {L"29.97", 30000, 1001},  {L"30", 30, 1}, {L"50", 50, 1},
    {L"59.94", 60000, 1001},  {L"60", 60, 1}, {L"120", 120, 1},
};
Text FormatFrameRate(unsigned num, unsigned den) noexcept {
    Text text{};
    for (const auto& rate : frameRates) {
        if (num == rate.numerator && den == rate.denominator) {
            wcscpy_s(text.data(), text.size(), rate.label);
            return text;
        }
    }
    if (den == 1) swprintf_s(text.data(), text.size(), L"%u", num);
    else swprintf_s(text.data(), text.size(), L"%u/%u", num, den);
    return text;
}
bool FrameRate(const Text& text, unsigned& num, unsigned& den) noexcept {
    for (const auto& rate : frameRates) {
        if (wcscmp(text.data(), rate.label) == 0) {
            num = rate.numerator;
            den = rate.denominator;
            return true;
        }
    }
    const auto* p = text.data();
    den = 1;
    if (!UnsignedNumber(p, num) || num > 240000) return false;
    if (*p == L'/') {
        ++p;
        if (!UnsignedNumber(p, den) || den > 1000000) return false;
    }
    return !*p && prefs::ValidRate(num, den);
}
INT_PTR CALLBACK MeasureDialog(HWND, UINT, WPARAM, LPARAM) { return FALSE; }

class SettingsPage final : public CUnknown, public IPropertyPage {
    ComPtr<IPropertyPageSite> site_;
    ComPtr<IPageSettings> settings_;
    ComPtr<IPageEffectLibrary> library_;
    ComPtr<IZPAudVizEffects> effects_;
    HWND window_{};
    PageSettings baseline_{}, draft_{};
    Text rate_{}, message_{};
    std::array<ZPEffectParameterInfo, effects::MaxParameters> controls_{};
    std::array<Text, effects::MaxParameters> values_{};
    std::array<std::array<wchar_t, 300>, 3> palettes_{};
    unsigned count_{}, paletteId_{}, parameter_{};
    bool dirty_{}, filling_{};

    LRESULT Combo(int id, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
        return SendDlgItemMessageW(window_, id, msg, w, l);
    }
    int Choice(int id) const { return static_cast<int>(Combo(id, CB_GETCURSEL)); }
    void Add(int id, const wchar_t* label) { Combo(id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)); }
    void Dirty(bool value) {
        if (dirty_ == value) return;
        dirty_ = value;
        if (site_) site_->OnStatusChange(value ? PROPPAGESTATUS_DIRTY : 0);
    }
    void Message(const wchar_t* text) {
        wcsncpy_s(message_.data(), message_.size(), text, _TRUNCATE);
        if (window_) SetDlgItemTextW(window_, IDC_MESSAGE, message_.data());
    }
    HRESULT LoadControls() {
        ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
        HRESULT hr = effects_->GetCatalog(&catalog);
        if (FAILED(hr)) return hr;
        ZPEffectInfo info{sizeof(info), 1};
        wchar_t name[300];
        unsigned needed;
        bool found = false;
        if (window_) Combo(IDC_EFFECT, CB_RESETCONTENT);
        for (unsigned i = 0; i < catalog.count; ++i) {
            ZPEffectInfo item{sizeof(item), 1};
            hr = effects_->GetEffect(i, &item, name, _countof(name), &needed);
            if (FAILED(hr)) return hr;
            if (window_) {
                const auto row = Combo(IDC_EFFECT, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
                if (row < 0) return E_OUTOFMEMORY;
                Combo(IDC_EFFECT, CB_SETITEMDATA, row, item.id);
                if (item.id == draft_.effect.id) Combo(IDC_EFFECT, CB_SETCURSEL, row);
            }
            if (item.id == draft_.effect.id) { info = item; found = true; }
        }
        if (!found || info.parameterCount > controls_.size() || info.paletteCount > palettes_.size())
            return ZP_E_EFFECT_NOT_AVAILABLE;
        count_ = info.parameterCount;
        paletteId_ = 0;
        if (window_) Combo(IDC_PARAMETER, CB_RESETCONTENT);
        for (unsigned i = 0; i < count_; ++i) {
            controls_[i] = {sizeof(ZPEffectParameterInfo), 1};
            hr = effects_->GetParameter(info.id, i, &controls_[i], name, _countof(name), &needed);
            if (FAILED(hr)) return hr;
            if (window_) Add(IDC_PARAMETER, name);
        }
        for (unsigned i = 0; i < info.paletteCount; ++i) {
            ZPEffectPaletteInfo palette{sizeof(palette), 1};
            hr = effects_->GetPalette(info.id, i, &palette, palettes_[i].data(),
                                      static_cast<unsigned>(palettes_[i].size()), &needed);
            if (FAILED(hr)) return hr;
            paletteId_ = palette.parameterId;
        }
        if (window_) {
            // projectM renders at the negotiated video size at every quality setting.
            EnableWindow(GetDlgItem(window_, IDC_QUALITY), info.family != 9);
            EnableWindow(GetDlgItem(window_, IDC_QUALITY_LABEL), info.family != 9);
            Combo(IDC_PALETTE, CB_RESETCONTENT);
            for (unsigned i = 0; i < info.paletteCount; ++i) Add(IDC_PALETTE, palettes_[i].data());
            Combo(IDC_PARAMETER, CB_SETCURSEL, parameter_);
            ShowValue();
        }
        return S_OK;
    }
    void ShowValue() {
        const HWND edit = GetDlgItem(window_, IDC_VALUE);
        const HWND list = GetDlgItem(window_, IDC_PALETTE);
        const bool hasValue = parameter_ < count_;
        const bool palette = hasValue && paletteId_ && controls_[parameter_].id == paletteId_;
        if (!hasValue || palette) ShowWindow(edit, SW_HIDE);
        if (!palette) {
            SendMessageW(list, CB_SHOWDROPDOWN, FALSE, 0);
            ShowWindow(list, SW_HIDE);
        }
        wchar_t hint[120]{};
        if (palette) {
            Combo(IDC_PALETTE, CB_SETCURSEL, _wtoi(values_[parameter_].data()));
            ShowWindow(list, SW_SHOWNA);
        } else if (hasValue) {
            const auto& p = controls_[parameter_];
            SetWindowTextW(edit, values_[parameter_].data());
            swprintf_s(hint, L"%s to %s%s", FormatValue(p.minimum).data(), FormatValue(p.maximum).data(),
                       p.type == ZP_EFFECT_INTEGER ? L" (whole numbers)" : L"");
            ShowWindow(edit, SW_SHOWNA);
        }
        SetDlgItemTextW(window_, IDC_RANGE, hint);

        // The edit border and the closed combo can have different heights at the
        // current DPI. Erase the whole shared area, including any exposed strip.
        RECT editRect{}, listRect{}, area{};
        GetWindowRect(edit, &editRect);
        GetWindowRect(list, &listRect);
        UnionRect(&area, &editRect, &listRect);
        MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&area), 2);
        RedrawWindow(window_, &area, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    HRESULT Fill() {
        filling_ = true;
        EnableWindow(GetDlgItem(window_, IDC_MANAGE_EFFECTS), library_ != nullptr);
        const HRESULT hr = LoadControls();
        Combo(IDC_QUALITY, CB_SETCURSEL, draft_.effect.quality);
        SetDlgItemTextW(window_, IDC_RATE, rate_.data());
        CheckDlgButton(window_, IDC_AUTO_RESOLUTION, draft_.autoResolution ? BST_CHECKED : BST_UNCHECKED);
        Combo(IDC_LIMIT, CB_SETCURSEL, draft_.output.resolutionLimit == ZP_RESOLUTION_4K ? 1 : 0);
        SetDlgItemTextW(window_, IDC_MESSAGE, message_.data());
        filling_ = false;
        return hr;
    }
    HRESULT Read() {
        HRESULT hr = settings_->ReadPageSettings(&baseline_);
        if (FAILED(hr)) return hr;
        draft_ = baseline_;
        const auto& out = draft_.output;
        rate_ = FormatFrameRate(out.fpsNumerator, out.fpsDenominator);
        for (unsigned i = 0; i < values_.size(); ++i) values_[i] = FormatValue(draft_.effect.values[i]);
        parameter_ = 0;
        Message(baseline_.reconnect ? L"Output settings are waiting for the video pin to reconnect." : L"");
        Dirty(false);
        return window_ ? Fill() : S_OK;
    }
    void Change(unsigned id, unsigned notification) {
        if (filling_ || !settings_) return;
        if (id == IDC_MANAGE_EFFECTS && notification == BN_CLICKED && library_) {
            EffectManager manager{effects_.Get(), library_.Get(), baseline_.effect.id, draft_.effect.id};
            if (manager.Open(window_) == -1) { Message(L"Could not open the effect manager."); return; }
            if (manager.changed) {
                PageSettings current{};
                if (FAILED(settings_->ReadPageSettings(&current))) { Message(L"Could not refresh settings."); return; }
                if (manager.removedBaseline) {
                    if (current.revision == baseline_.revision + 1 && current.lastRemoval == baseline_.effect.id)
                        baseline_.revision = current.revision;
                    baseline_.effect = current.effect;
                }
                if (manager.removedDraft) {
                    draft_.effect = current.effect;
                    parameter_ = 0;
                    for (unsigned i = 0; i < values_.size(); ++i) values_[i] = FormatValue(draft_.effect.values[i]);
                }
                if (FAILED(Fill())) Message(L"Could not refresh the effect list.");
            }
            return;
        }
        if (id == IDC_PARAMETER && notification == CBN_SELCHANGE) {
            parameter_ = Choice(id);
            filling_ = true; ShowValue(); filling_ = false;
            return;
        }
        if (id == IDC_EFFECT && notification == CBN_SELCHANGE) {
            const auto selected = static_cast<unsigned>(Combo(id, CB_GETITEMDATA, Choice(id)));
            parameter_ = 0;
            if (selected == baseline_.effect.id) draft_.effect = baseline_.effect;
            else {
                ComPtr<IZPAudVizSettings> api;
                ZPSettingsSnapshot saved{sizeof(saved),1};
                if (FAILED(effects_.As(&api)) || FAILED(api->ReadSettings(selected,&saved))) {
                    Read(); Message(L"Could not load this effect's settings."); return;
                }
                draft_.effect = {};
                draft_.effect.id = selected;
                draft_.effect.quality = saved.quality;
                for (unsigned i = 0; i < saved.count; ++i) draft_.effect.values[i] = saved.values[i].value;
            }
            for (unsigned i = 0; i < values_.size(); ++i) values_[i] = FormatValue(draft_.effect.values[i]);
            filling_ = true;
            Combo(IDC_QUALITY, CB_SETCURSEL, draft_.effect.quality);
            const HRESULT hr = LoadControls();
            filling_ = false;
            if (FAILED(hr)) { Read(); Message(L"Could not load this effect's controls."); return; }
        } else if (id == IDC_RESET_EFFECT && notification == BN_CLICKED) {
            for (unsigned i = 0; i < count_; ++i) values_[i] = FormatValue(controls_[i].defaultValue);
            filling_ = true; ShowValue(); filling_ = false;
        } else if (id == IDC_QUALITY && notification == CBN_SELCHANGE) draft_.effect.quality = Choice(id);
        else if (id == IDC_AUTO_RESOLUTION && notification == BN_CLICKED)
            draft_.autoResolution = IsDlgButtonChecked(window_, id) == BST_CHECKED;
        else if (id == IDC_LIMIT && notification == CBN_SELCHANGE)
            draft_.output.resolutionLimit = Choice(id) == 1 ? ZP_RESOLUTION_4K : ZP_RESOLUTION_1440P;
        else if (id == IDC_PALETTE && notification == CBN_SELCHANGE && parameter_ < count_)
            values_[parameter_] = FormatValue(static_cast<float>(Choice(id)));
        else if (id == IDC_RATE && notification == CBN_SELCHANGE)
            Combo(id, CB_GETLBTEXT, Choice(id), reinterpret_cast<LPARAM>(rate_.data()));
        else if ((id == IDC_RATE && notification == CBN_EDITCHANGE) ||
                 ((id == IDC_VALUE && parameter_ < count_) && notification == EN_CHANGE)) {
            Text& text = id == IDC_RATE ? rate_ : values_[parameter_];
            GetDlgItemTextW(window_, id, text.data(), static_cast<int>(text.size()));
        } else return;
        Message(L"");
        Dirty(true);
    }
    static INT_PTR CALLBACK Dialog(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<SettingsPage*>(GetWindowLongPtrW(hwnd, DWLP_USER));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<SettingsPage*>(l);
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
            self->window_ = hwnd;
            return FALSE;
        }
        if (self && msg == WM_COMMAND) self->Change(LOWORD(w), HIWORD(w));
        if (self && msg == WM_NCDESTROY) self->window_ = nullptr;
        return FALSE;
    }

  public:
    SettingsPage() : CUnknown(NAME("ZP AudViz settings"), nullptr) {}
    ~SettingsPage() override { if (window_) DestroyWindow(window_); }
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IPropertyPage) return GetInterface(static_cast<IPropertyPage*>(this), out);
        return CUnknown::NonDelegatingQueryInterface(iid, out);
    }
    STDMETHODIMP SetPageSite(IPropertyPageSite* site) override {
        if (site && site_) return E_UNEXPECTED;
        site_ = site;
        return S_OK;
    }
    STDMETHODIMP SetObjects(ULONG count, IUnknown** items) override {
        if (!count) {
            settings_.Reset(); effects_.Reset(); library_.Reset(); Dirty(false);
            if (window_) EnableWindow(window_, FALSE);
            return S_OK;
        }
        if (count != 1) return E_INVALIDARG;
        if (!items || !*items) return E_POINTER;
        ComPtr<IPageSettings> settings;
        ComPtr<IZPAudVizEffects> effects;
        HRESULT hr = (*items)->QueryInterface(IID_PPV_ARGS(&settings));
        if (SUCCEEDED(hr)) hr = (*items)->QueryInterface(IID_PPV_ARGS(&effects));
        if (FAILED(hr)) return hr;
        library_.Reset();
        (*items)->QueryInterface(IID_PPV_ARGS(&library_));
        settings_ = std::move(settings); effects_ = std::move(effects);
        if (window_) EnableWindow(window_, TRUE);
        return Read();
    }
    STDMETHODIMP GetPageInfo(PROPPAGEINFO* info) override {
        if (!info) return E_POINTER;
        *info = {};
        info->cb = sizeof(*info);
        HWND measure = CreateDialogParamW(g_hInst, MAKEINTRESOURCEW(IDD_AUDVIZ_SETTINGS), HWND_MESSAGE, MeasureDialog, 0);
        if (!measure) return HRESULT_FROM_WIN32(GetLastError());
        RECT rect{};
        GetWindowRect(measure, &rect);
        DestroyWindow(measure);
        info->size = {rect.right - rect.left, rect.bottom - rect.top};
        return AMGetWideString(L"Audio visualization", &info->pszTitle);
    }
    STDMETHODIMP Activate(HWND parent, LPCRECT rect, BOOL) override {
        if (!rect || !parent) return E_POINTER;
        if (window_ || !settings_) return E_UNEXPECTED;
        if (!CreateDialogParamW(g_hInst, MAKEINTRESOURCEW(IDD_AUDVIZ_SETTINGS), parent, Dialog, reinterpret_cast<LPARAM>(this)))
            return HRESULT_FROM_WIN32(GetLastError());
        filling_ = true;
        Combo(IDC_VALUE, EM_SETLIMITTEXT, 70);
        Combo(IDC_RATE, CB_LIMITTEXT, 70);
        for (auto s : {L"Low", L"Balanced", L"High"}) Add(IDC_QUALITY, s);
        for (auto s : {L"1440p", L"4K (2160p)"}) Add(IDC_LIMIT, s);
        for (const auto& rate : frameRates) Add(IDC_RATE, rate.label);
        HRESULT hr = Fill();
        if (SUCCEEDED(hr)) hr = Move(rect);
        if (FAILED(hr)) Deactivate();
        else Show(SW_SHOW);
        return hr;
    }
    STDMETHODIMP Deactivate() override {
        if (!window_) return E_UNEXPECTED;
        DestroyWindow(window_);
        return S_OK;
    }
    STDMETHODIMP Show(UINT cmd) override {
        if (!window_) return E_UNEXPECTED;
        if (cmd != SW_HIDE && cmd != SW_SHOW && cmd != SW_SHOWNORMAL) return E_INVALIDARG;
        ShowWindow(window_, cmd == SW_HIDE ? SW_HIDE : SW_SHOWNA);
        return S_OK;
    }
    STDMETHODIMP Move(LPCRECT rect) override {
        if (!rect) return E_POINTER;
        if (!window_) return E_UNEXPECTED;
        if (!SetWindowPos(window_, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                          SWP_NOACTIVATE | SWP_NOZORDER)) return HRESULT_FROM_WIN32(GetLastError());
        return S_OK;
    }
    STDMETHODIMP IsPageDirty() override { return dirty_ ? S_OK : S_FALSE; }
    STDMETHODIMP Apply() override {
        if (!settings_) return E_UNEXPECTED;
        if (!dirty_) return S_OK;
        if (!FrameRate(rate_, draft_.output.fpsNumerator, draft_.output.fpsDenominator)) {
            Message(L"Choose a listed rate, or enter a whole number or fraction from 1 to 240 fps."); return E_INVALIDARG;
        }
        for (unsigned i = 0; i < count_; ++i) {
            const auto& p = controls_[i];
            float& value = draft_.effect.values[i];
            if (!ParseValue(values_[i], value) || value < p.minimum || value > p.maximum ||
                (p.type == ZP_EFFECT_INTEGER && std::floor(value) != value)) {
                parameter_ = i;
                if (window_) {
                    filling_ = true; Combo(IDC_PARAMETER, CB_SETCURSEL, i); ShowValue(); filling_ = false;
                }
                Message(L"Enter a value in the range shown for this parameter."); return E_INVALIDARG;
            }
        }
        const HRESULT hr = settings_->ApplyPageSettings(baseline_, draft_);
        if (hr == ZP_E_EFFECT_STALE) {
            Read(); Message(L"The host changed these settings. Review the current values and apply your edits again.");
        } else if (FAILED(hr)) Message(L"The filter could not apply these settings.");
        else {
            const HRESULT read = Read();

            return read;
        }
        return hr;
    }
    STDMETHODIMP Help(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAccelerator(MSG* msg) override {
        if (!msg) return E_POINTER;
        return window_ && (msg->hwnd == window_ || IsChild(window_, msg->hwnd)) &&
               msg->message >= WM_KEYFIRST && msg->message <= WM_KEYLAST &&
               IsDialogMessageW(window_, msg) ? S_OK : S_FALSE;
    }
};
} // namespace

HRESULT MakePropertyPage(REFIID iid, void** result) noexcept {
    auto* page = new (std::nothrow) SettingsPage;
    if (!page) return E_OUTOFMEMORY;
    page->NonDelegatingAddRef();
    const HRESULT hr = page->NonDelegatingQueryInterface(iid, result);
    page->NonDelegatingRelease();
    return hr;
}
} // namespace zp
