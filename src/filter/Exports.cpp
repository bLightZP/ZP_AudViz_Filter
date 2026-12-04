#include "filter/Filter.h"
#include "effects/Scripts.h"
#include <new>
HINSTANCE g_hInst = nullptr;
namespace {
std::atomic<long> factoryCount{0}, serverLocks{0};
class Factory final : public IClassFactory {
    std::atomic<ULONG> refs_{1};
    const bool propertyPage_;

  public:
    explicit Factory(bool propertyPage) : propertyPage_(propertyPage) { ++factoryCount; }
    ~Factory() { --factoryCount; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory)
            return E_NOINTERFACE;
        *result = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto refs = --refs_;
        if (!refs)
            delete this;
        return refs;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (outer)
            return CLASS_E_NOAGGREGATION;
        if (propertyPage_)
            return zp::MakePropertyPage(iid, result);
        try {
            HRESULT hr = S_OK;
            auto* filter = new zp::Filter(&hr);
            filter->NonDelegatingAddRef();
            if (SUCCEEDED(hr))
                hr = filter->NonDelegatingQueryInterface(iid, result);
            filter->NonDelegatingRelease();
            return hr;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_UNEXPECTED;
        }
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock)
            ++serverLocks;
        else if (serverLocks > 0)
            --serverLocks;
        else
            return E_UNEXPECTED;
        return S_OK;
    }
};
} // namespace
extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID iid, void** result) {
    if (!result)
        return E_POINTER;
    *result = nullptr;
    if (clsid != CLSID_ZPAudViz && clsid != CLSID_ZPAudVizPropertyPage)
        return CLASS_E_CLASSNOTAVAILABLE;
    try {
        auto* factory = new Factory(clsid == CLSID_ZPAudVizPropertyPage);
        auto hr = factory->QueryInterface(iid, result);
        factory->Release();
        return hr;
    } catch (...) {
        return E_OUTOFMEMORY;
    }
}
extern "C" HRESULT __stdcall DllCanUnloadNow() {
    return CBaseObject::ObjectsActive() == 0 && factoryCount == 0 && serverLocks == 0 && !zp::effects::ScriptWorkerActive() ? S_OK : S_FALSE;
}
// Manual registration is scoped to the calling user and the DLL's native registry view.
namespace {
#include "filter_data.h"
constexpr wchar_t filterId[] = L"{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}";
constexpr wchar_t filterKey[] = L"Software\\Classes\\CLSID\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}";
constexpr wchar_t pageKey[] = L"Software\\Classes\\CLSID\\{78309286-3529-4658-8127-773263B316C1}";
constexpr wchar_t instanceKey[] = L"Software\\Classes\\CLSID\\{083863F1-70DE-11D0-BD40-00A0C911CE86}"
                                  L"\\Instance\\{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}";
HRESULT ModulePath(wchar_t (&path)[32768]) {
    const DWORD n = GetModuleFileNameW(g_hInst, path, _countof(path));
    if (!n) return HRESULT_FROM_WIN32(GetLastError());
    return n < _countof(path) ? S_OK : HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
}
LSTATUS SetText(HKEY key, const wchar_t* subkey, const wchar_t* name, const wchar_t* text) {
    return RegSetKeyValueW(key, subkey, name, REG_SZ, text, DWORD((wcslen(text) + 1) * sizeof(wchar_t)));
}
LSTATUS RegisterClass(const wchar_t* subkey, const wchar_t* path, const wchar_t* model) {
    HKEY key{};
    auto err = RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (err != ERROR_SUCCESS) return err;
    err = SetText(key, L"InprocServer32", nullptr, path);
    if (err == ERROR_SUCCESS) err = SetText(key, L"InprocServer32", L"ThreadingModel", model);
    RegCloseKey(key);
    return err;
}
LSTATUS RemoveOwned(const wchar_t* subkey, const wchar_t* path, bool filter) {
    HKEY key{};
    auto err = RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_READ | KEY_WRITE, &key);
    if (err == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
    if (err != ERROR_SUCCESS) return err;
    wchar_t registered[32768];
    DWORD bytes = sizeof(registered);
    err = RegGetValueW(key, L"InprocServer32", nullptr, RRF_RT_REG_SZ, nullptr, registered, &bytes);
    if (err == ERROR_SUCCESS && !_wcsicmp(path, registered)) {
        if (filter) {
            err = RegDeleteKeyW(HKEY_CURRENT_USER, instanceKey);
            if (err == ERROR_FILE_NOT_FOUND) err = ERROR_SUCCESS;
        }
        if (err == ERROR_SUCCESS) err = RegDeleteKeyW(key, L"InprocServer32");
        if (err == ERROR_SUCCESS) err = RegDeleteKeyW(HKEY_CURRENT_USER, subkey);
    }
    RegCloseKey(key);
    return err == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : err;
}
}
STDAPI DllRegisterServer() {
    wchar_t path[32768];
    const HRESULT hr = ModulePath(path);
    if (FAILED(hr)) return hr;
    auto err = RegisterClass(filterKey, path, L"Both");
    if (err == ERROR_SUCCESS) err = RegisterClass(pageKey, path, L"Apartment");
    if (err == ERROR_SUCCESS) err = SetText(HKEY_CURRENT_USER, instanceKey, L"FriendlyName", L"ZP AudViz");
    if (err == ERROR_SUCCESS) err = RegSetKeyValueW(HKEY_CURRENT_USER, instanceKey, L"FilterData",
                                                    REG_BINARY, filterData, sizeof(filterData));
    if (err == ERROR_SUCCESS) err = SetText(HKEY_CURRENT_USER, instanceKey, L"CLSID", filterId);
    return HRESULT_FROM_WIN32(err);
}
STDAPI DllUnregisterServer() {
    wchar_t path[32768];
    const HRESULT hr = ModulePath(path);
    if (FAILED(hr)) return hr;
    const auto filter = RemoveOwned(filterKey, path, true);
    const auto page = RemoveOwned(pageKey, path, false);
    return HRESULT_FROM_WIN32(filter == ERROR_SUCCESS ? page : filter);
}
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH)
        g_hInst = instance;
#ifdef DEBUG
    if (reason == DLL_PROCESS_DETACH) {
        extern BOOL m_bInit;
        if (m_bInit)
            DbgTerminate();
    }
#endif
    return TRUE;
}
