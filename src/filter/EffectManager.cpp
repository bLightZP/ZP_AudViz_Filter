#include "filter/EffectManager.h"
#include "filter/PropertyPageIds.h"
#include "effects/EffectLibrary.h"
#include <commdlg.h>
#include <string>
#include <array>

extern HINSTANCE g_hInst;
namespace zp {
namespace {
unsigned Selected(HWND dlg) {
    const auto index = SendDlgItemMessageW(dlg, IDC_LIBRARY_LIST, LB_GETCURSEL, 0, 0);
    return index == LB_ERR ? 0 : static_cast<unsigned>(SendDlgItemMessageW(dlg, IDC_LIBRARY_LIST, LB_GETITEMDATA, index, 0));
}
void Selection(HWND dlg) {
    const auto id = Selected(dlg);
    const auto row = SendDlgItemMessageW(dlg, IDC_LIBRARY_LIST, LB_GETCURSEL, 0, 0);
    const auto count = SendDlgItemMessageW(dlg, IDC_LIBRARY_LIST, LB_GETCOUNT, 0, 0);
    const bool up = row > 0, down = row >= 0 && row + 1 < count;
    EnableWindow(GetDlgItem(dlg, IDC_LIBRARY_TOP), up);
    EnableWindow(GetDlgItem(dlg, IDC_LIBRARY_UP), up);
    EnableWindow(GetDlgItem(dlg, IDC_LIBRARY_DOWN), down);
    EnableWindow(GetDlgItem(dlg, IDC_LIBRARY_BOTTOM), down);
    EnableWindow(GetDlgItem(dlg, IDC_LIBRARY_REMOVE), id && id != ZP_EFFECT_RIBBON);
    SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, id == ZP_EFFECT_RIBBON ? L"Stereo Ribbon is built in and always available." : L"");
}
void Refresh(HWND dlg, EffectManager& manager, unsigned preferred) {
    const auto list = GetDlgItem(dlg, IDC_LIBRARY_LIST);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    ZPEffectCatalogInfo catalog{sizeof(catalog), 1};
    HRESULT hr = manager.catalog->GetCatalog(&catalog);
    int selected = 0;
    for (unsigned i = 0; SUCCEEDED(hr) && i < catalog.count; ++i) {
        wchar_t name[300]{};
        unsigned required{};
        ZPEffectInfo effect{sizeof(effect), 1};
        hr = manager.catalog->GetEffect(i, &effect, name, _countof(name), &required);
        if (FAILED(hr)) break;
        std::wstring label = name;
        if (effect.id == ZP_EFFECT_RIBBON) label += L" (built in)";
        else if (effect.family != 9) label += L" (HLSL)";
        const auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (row < 0) { hr = E_OUTOFMEMORY; break; }
        SendMessageW(list, LB_SETITEMDATA, row, effect.id);
        if (effect.id == preferred) selected = static_cast<int>(row);
    }
    SendMessageW(list, LB_SETCURSEL, selected, 0);
    Selection(dlg);
    if (FAILED(hr)) SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Could not load the complete effect list.");
}
void Move(HWND dlg, EffectManager& manager, effects::LibraryMove move) {
    const auto id = Selected(dlg);
    if (!id) return;
    bool changed{};
    const auto error = effects::MoveEffect(id, move, changed);
    manager.changed |= changed;
    Refresh(dlg, manager, id);
    if (!error.empty()) SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, error.c_str());
}
void Add(HWND dlg, EffectManager& manager) {
    std::array<wchar_t, 32768> path{};
    OPENFILENAMEW file{sizeof(file)};
    file.hwndOwner = dlg;
    file.lpstrFilter = L"Effect scripts (*.hlsl, *.milk)\0*.hlsl;*.milk\0HLSL shaders (*.hlsl)\0*.hlsl\0MilkDrop presets (*.milk)\0*.milk\0";
    file.lpstrFile = path.data();
    file.nMaxFile = static_cast<DWORD>(path.size());
    file.lpstrTitle = L"Add an effect to the shared library";
    file.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&file)) {
        if (CommDlgExtendedError()) SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Windows could not open the file picker.");
        return;
    }
    wchar_t error[512] = L"Could not add the effect.";
    unsigned id{};
    if (FAILED(manager.library->AddLibraryEffect(path.data(), &id, error, _countof(error)))) {
        SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, error);
        return;
    }
    manager.changed = true;
    Refresh(dlg, manager, id);
    SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Added to the shared library. Select the effect on the property page to use it.");
}
INT_PTR CALLBACK ConfirmRemoveDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetDlgItemTextW(dlg, IDC_REMOVE_NAME, reinterpret_cast<LPCWSTR>(l));
        SetFocus(GetDlgItem(dlg, IDCANCEL));
        return FALSE;
    }
    if (msg == WM_CLOSE) { EndDialog(dlg, IDCANCEL); return TRUE; }
    if (msg == WM_COMMAND && (LOWORD(w) == IDYES || LOWORD(w) == IDCANCEL)) {
        EndDialog(dlg, LOWORD(w));
        return TRUE;
    }
    return FALSE;
}
void Remove(HWND dlg, EffectManager& manager) {
    const unsigned id = Selected(dlg);
    if (!id || id == ZP_EFFECT_RIBBON) return;
    const HWND list = GetDlgItem(dlg, IDC_LIBRARY_LIST);
    const auto row = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const auto length = SendMessageW(list, LB_GETTEXTLEN, row, 0);
    if (length == LB_ERR) return;
    std::wstring label(static_cast<size_t>(length) + 1, L'\0');
    if (SendMessageW(list, LB_GETTEXT, row, reinterpret_cast<LPARAM>(label.data())) == LB_ERR) return;
    const auto answer = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_CONFIRM_REMOVE), dlg,
                                        ConfirmRemoveDialog, reinterpret_cast<LPARAM>(label.c_str()));
    if (answer == -1) SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Could not open the removal confirmation.");
    if (answer != IDYES) return;

    wchar_t error[512] = L"Could not remove the effect.";
    if (FAILED(manager.library->RemoveLibraryEffect(id, error, _countof(error)))) {
        Refresh(dlg, manager, id);
        SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, error);
        return;
    }
    manager.changed = true;
    manager.removedBaseline |= id == manager.baseline;
    manager.removedDraft |= id == manager.draft;
    Refresh(dlg, manager, ZP_EFFECT_RIBBON);
    SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Removed from the shared library. You can add the original file again.");
}
INT_PTR CALLBACK ManagerDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    auto* manager = reinterpret_cast<EffectManager*>(GetWindowLongPtrW(dlg, DWLP_USER));
    try {
        if (msg == WM_INITDIALOG) {
            SetWindowLongPtrW(dlg, DWLP_USER, l);
            manager = reinterpret_cast<EffectManager*>(l);
            Refresh(dlg, *manager, manager->draft);
            return TRUE;
        }
        if (msg == WM_CLOSE) { EndDialog(dlg, IDCANCEL); return TRUE; }
        if (msg != WM_COMMAND || !manager) return FALSE;
        switch (LOWORD(w)) {
        case IDOK: case IDCANCEL: EndDialog(dlg, LOWORD(w)); return TRUE;
        case IDC_LIBRARY_ADD: Add(dlg, *manager); return TRUE;
        case IDC_LIBRARY_REMOVE: Remove(dlg, *manager); return TRUE;
        case IDC_LIBRARY_TOP: Move(dlg, *manager, effects::LibraryMove::Top); return TRUE;
        case IDC_LIBRARY_UP: Move(dlg, *manager, effects::LibraryMove::Up); return TRUE;
        case IDC_LIBRARY_DOWN: Move(dlg, *manager, effects::LibraryMove::Down); return TRUE;
        case IDC_LIBRARY_BOTTOM: Move(dlg, *manager, effects::LibraryMove::Bottom); return TRUE;
        case IDC_LIBRARY_LIST:
            if (HIWORD(w) == LBN_SELCHANGE) Selection(dlg);
            return TRUE;
        }
    } catch (...) { SetDlgItemTextW(dlg, IDC_LIBRARY_STATUS, L"Windows could not complete this library operation."); }
    return FALSE;
}
}
INT_PTR EffectManager::Open(HWND parent) {
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_EFFECT_MANAGER), parent, ManagerDialog, reinterpret_cast<LPARAM>(this));
}
}
