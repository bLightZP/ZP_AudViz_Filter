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
// Optional installer entry points for hosts that use OleCreatePropertyFrame.
// Only the page class is registered. DirectShow graph building and merit are unaffected.
namespace {
constexpr wchar_t pageClass[] = L"Software\\Classes\\CLSID\\{78309286-3529-4658-8127-773263B316C1}";
HRESULT ModulePath(wchar_t (&path)[32768]) {
    const DWORD n = GetModuleFileNameW(g_hInst, path, _countof(path));
    if (!n) return HRESULT_FROM_WIN32(GetLastError());
    return n < _countof(path) ? S_OK : HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
}
}
STDAPI DllRegisterServer() {
    wchar_t path[32768];
    const HRESULT hr = ModulePath(path);
    if (FAILED(hr)) return hr;
    HKEY key;
    auto err = RegCreateKeyExW(HKEY_CURRENT_USER, pageClass, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (err != ERROR_SUCCESS) return HRESULT_FROM_WIN32(err);
    constexpr wchar_t threading[] = L"Apartment";
    err = RegSetKeyValueW(key, L"InprocServer32", L"ThreadingModel", REG_SZ, threading, sizeof(threading));
    if (err == ERROR_SUCCESS)
        err = RegSetKeyValueW(key, L"InprocServer32", nullptr, REG_SZ, path,
                              static_cast<DWORD>((wcslen(path) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return HRESULT_FROM_WIN32(err);
}
STDAPI DllUnregisterServer() {
    wchar_t path[32768], registered[32768];
    const HRESULT hr = ModulePath(path);
    if (FAILED(hr)) return hr;
    HKEY key;
    auto err = RegOpenKeyExW(HKEY_CURRENT_USER, pageClass, 0, KEY_READ | KEY_WRITE, &key);
    if (err == ERROR_FILE_NOT_FOUND) return S_OK;
    if (err != ERROR_SUCCESS) return HRESULT_FROM_WIN32(err);
    DWORD bytes = sizeof(registered);
    err = RegGetValueW(key, L"InprocServer32", nullptr, RRF_RT_REG_SZ, nullptr, registered, &bytes);
    const bool owned = err == ERROR_SUCCESS && !_wcsicmp(path, registered);
    if (owned) err = RegDeleteKeyW(key, L"InprocServer32");
    RegCloseKey(key);
    if (owned && err == ERROR_SUCCESS) err = RegDeleteKeyW(HKEY_CURRENT_USER, pageClass);
    return err == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(err);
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
