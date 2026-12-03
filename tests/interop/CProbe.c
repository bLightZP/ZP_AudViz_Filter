#include "ZPAudVizHost.h"
#include <stdio.h>

static HRESULT InspectFilter(IBaseFilter* filter) {
    IZPAudVizControl* control = NULL;
    IZPAudVizEffects* effects = NULL;
    IZPAudVizViewport* viewport = NULL;
    IPin* pin = NULL;
    const WCHAR* ids[] = {ZP_PIN_ID_INPUT, ZP_PIN_ID_AUDIO, ZP_PIN_ID_VIDEO};
    ZPAudVizCapabilities caps = {sizeof(caps), ZP_ABI_VERSION};
    ZPEffectCatalogInfo catalog = {sizeof(catalog), ZP_EFFECTS_VERSION};
    ZPEffectInfo info = {sizeof(info), ZP_EFFECTS_VERSION};
    ZPAudVizConfiguration config = ZPAudVizDefaultConfiguration();
    ZPEffectSelection selection = ZPAudVizDefaultSelection(ZP_EFFECT_RIBBON);
    uint32_t required = 0;
    HRESULT hr = filter->lpVtbl->QueryInterface(filter, &IID_IZPAudVizControl, (void**)&control);
    if (FAILED(hr)) goto done;
    hr = control->lpVtbl->GetCapabilities(control, &caps);
    if (FAILED(hr)) goto done;
    hr = control->lpVtbl->SetConfiguration(control, &config);
    if (FAILED(hr)) goto done;
    hr = filter->lpVtbl->QueryInterface(filter, &IID_IZPAudVizViewport, (void**)&viewport);
    if (FAILED(hr)) goto done;
    hr = viewport->lpVtbl->SetViewportSize(viewport, 321, 179);
    if (FAILED(hr)) goto done;
    hr = filter->lpVtbl->QueryInterface(filter, &IID_IZPAudVizEffects, (void**)&effects);
    if (FAILED(hr)) goto done;
    hr = effects->lpVtbl->GetCatalog(effects, &catalog);
    if (FAILED(hr)) goto done;
    if (!catalog.count || selection.expectedRevision != UINT64_MAX) { hr = E_FAIL; goto done; }
    hr = effects->lpVtbl->GetEffect(effects, 0, &info, NULL, 0, &required);
    if (hr != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) || required < 2) { hr = E_FAIL; goto done; }
    for (unsigned i = 0; i < 3; ++i) {
        hr = filter->lpVtbl->FindPin(filter, ids[i], &pin);
        if (FAILED(hr)) goto done;
        pin->lpVtbl->Release(pin);
    }
done:
    if (viewport) viewport->lpVtbl->Release(viewport);
    if (effects) effects->lpVtbl->Release(effects);
    if (control) control->lpVtbl->Release(control);
    return hr;
}

int main(void) {
    IBaseFilter* filter = NULL;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) {
        hr = ZPAudVizCreateFilter(&filter);
        if (SUCCEEDED(hr)) {
            hr = InspectFilter(filter);
            filter->lpVtbl->Release(filter);
        }
        CoUninitialize();
    }
    if (FAILED(hr)) fprintf(stderr, "C host binding: HRESULT 0x%08lX\n", (unsigned long)hr);
    return FAILED(hr);
}
