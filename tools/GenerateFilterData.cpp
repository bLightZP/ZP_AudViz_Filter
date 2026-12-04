#include <windows.h>
#include <dshow.h>
#include <wrl/client.h>
#include <cstdio>
#include <filesystem>
#include <fstream>

// The Windows SDK Mapper sample declares IAMFilterData in fil_data.h.
// Ask quartz to serialize REGFILTER2 so the DLL and installer share the native format.
MIDL_INTERFACE("97F7C4D4-547B-4A5F-8332-536430AD2E4D") IAMFilterData : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE ParseFilterData(BYTE*, ULONG, BYTE**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFilterData(REGFILTER2*, BYTE**, ULONG*) = 0;
};

HRESULT Generate(const wchar_t* header, const wchar_t* nsis) {
    Microsoft::WRL::ComPtr<IAMFilterData> serializer;
    HRESULT hr = CoCreateInstance(CLSID_FilterMapper2, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&serializer));
    if (FAILED(hr)) return hr;
    const REGPINTYPES audio{&MEDIATYPE_Audio, &GUID_NULL}, video{&MEDIATYPE_Video, &MEDIASUBTYPE_RGB32};
    const REGFILTERPINS2 pins[] = {
        {0, 1, 1, &audio}, {REG_PINFLAG_B_OUTPUT, 1, 1, &audio}, {REG_PINFLAG_B_OUTPUT, 1, 1, &video}
    };
    REGFILTER2 filter{};
    filter.dwVersion = 2;
    filter.dwMerit = MERIT_DO_NOT_USE; // Visible to explicit selection, excluded from Intelligent Connect.
    filter.cPins2 = ARRAYSIZE(pins);
    filter.rgPins2 = pins;
    BYTE* bytes = nullptr;
    ULONG count{};
    hr = serializer->CreateFilterData(&filter, &bytes, &count);
    if (FAILED(hr)) return hr;
    std::ofstream cpp{std::filesystem::path(header)}, setup{std::filesystem::path(nsis)};
    cpp << "constexpr unsigned char filterData[] = {";
    setup << "!define AUDVIZ_FILTER_DATA ";
    for (ULONG i = 0; i < count; ++i) {
        char hex[3];
        sprintf_s(hex, "%02X", bytes[i]);
        cpp << "0x" << hex << ",";
        setup << hex;
    }
    cpp << "};\n";
    setup << "\n";
    CoTaskMemFree(bytes);
    cpp.close();
    setup.close();
    return cpp && setup ? S_OK : E_FAIL;
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const HRESULT hr = Generate(argv[1], argv[2]);
    CoUninitialize();
    if (FAILED(hr)) std::fprintf(stderr, "DirectShow filter data generation failed (0x%08lX)\n", hr);
    return FAILED(hr);
}
