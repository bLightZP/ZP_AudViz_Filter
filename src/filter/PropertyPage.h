#pragma once
#include <ocidl.h>
#include "ZPAudViz.h"
#include "effects/State.h"

namespace zp {
// DirectShow's widely implemented extension for creating unregistered pages.
MIDL_INTERFACE("03481710-D73E-4674-839F-03EDE2D60ED8") ISpecifyPropertyPages2 : public ISpecifyPropertyPages {
    virtual HRESULT STDMETHODCALLTYPE CreatePage(REFGUID clsid, IPropertyPage** page) = 0;
};

struct PageSettings {
    ZPAudVizConfiguration output{};
    effects::Request effect{};
    bool reconnect{};
    bool autoResolution = true;
    uint64_t revision{};
    unsigned lastRemoval{};
};

// Private connection between two objects in this DLL. Keep both host v1 vtables frozen.
MIDL_INTERFACE("B390E2E5-FAD1-411F-B9FA-CFA2B25F993B") IPageSettings : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE ReadPageSettings(PageSettings* settings) = 0;
    virtual HRESULT STDMETHODCALLTYPE ApplyPageSettings(const PageSettings& baseline, const PageSettings& edits) = 0;
};
MIDL_INTERFACE("B48260BD-13F1-4897-8908-E1AC58290923") IPageEffectLibrary : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE AddLibraryEffect(LPCWSTR path, unsigned* id, LPWSTR error, unsigned capacity) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveLibraryEffect(unsigned id, LPWSTR error, unsigned capacity) = 0;
};
HRESULT MakePropertyPage(REFIID iid, void** result) noexcept;
}
