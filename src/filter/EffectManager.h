#pragma once
#include "filter/PropertyPage.h"
#include "ZPAudVizEffects.h"

namespace zp {
struct EffectManager {
    IZPAudVizEffects* catalog;
    IPageEffectLibrary* library;
    unsigned baseline, draft;
    bool changed{}, removedBaseline{}, removedDraft{};
    INT_PTR Open(HWND parent);
};
}
