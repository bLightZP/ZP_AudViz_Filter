#include "effects/Catalog.h"
#include "effect_catalog.h"
#include "effects/Scripts.h"
#include <cwchar>
#include <cstring>
namespace zp::effects {
const Definition* Find(unsigned id, bool) noexcept {
    return id == ZP_EFFECT_RIBBON ? &GeneratedCatalog[0] : FindScript(id);
}
const Definition* At(unsigned index) noexcept {
    return index ? ScriptAt(index - 1) : &GeneratedCatalog[0];
}
unsigned Count() noexcept {
    return ScriptCount() + 1;
}
unsigned PlannedCount() noexcept {
    return ScriptCount();
}
ZPEffectCatalogInfo CatalogInfo() noexcept {
    unsigned fingerprint = 0;
    const unsigned count = ScriptCount(&fingerprint) + 1;
    return {
        sizeof(ZPEffectCatalogInfo), ZP_EFFECTS_VERSION, count, fingerprint ^ GeneratedCatalogRevision, {}};
}
HRESULT CopyName(const wchar_t* source, WCHAR* output, unsigned capacity, unsigned* required) noexcept {
    if (!required || (capacity && !output))
        return E_POINTER;
    const auto count = static_cast<unsigned>(std::wcslen(source)) + 1;
    *required = count;
    if (capacity < count)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    std::memcpy(output, source, count * sizeof(WCHAR));
    return S_OK;
}
} // namespace zp::effects
