#pragma once
#include "ZPAudViz.h"
#include "ZPAudVizSettings.h"
#include <dshow.h>

// Stable IPin::QueryId / IBaseFilter::FindPin strings.
#define ZP_PIN_ID_INPUT L"input"
#define ZP_PIN_ID_AUDIO L"audio"
#define ZP_PIN_ID_VIDEO L"video"

// Call from a COM-initialized thread. The caller owns the returned reference.
static inline HRESULT ZPAudVizCreateFilter(IBaseFilter** filter) {
#ifdef __cplusplus
    return CoCreateInstance(CLSID_ZPAudViz, nullptr, CLSCTX_INPROC_SERVER,
                            IID_IBaseFilter, reinterpret_cast<void**>(filter));
#else
    return CoCreateInstance(&CLSID_ZPAudViz, NULL, CLSCTX_INPROC_SERVER,
                            &IID_IBaseFilter, (void**)filter);
#endif
}

static inline ZPEffectSelection ZPAudVizDefaultSelection(uint32_t effectId) {
    ZPEffectSelection value = {sizeof(ZPEffectSelection), ZP_EFFECTS_VERSION, effectId,
                               ZP_EFFECT_BALANCED, 0, ZP_EFFECT_SEED_CONFIGURATION,
                               {0}, 0, ZP_EFFECT_ANY_REVISION};
    return value;
}
