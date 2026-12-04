#pragma once
#include "ZPAudVizEffects.h"
#include <array>
#include <atomic>
namespace zp::effects {
inline constexpr unsigned MaxParameters = 8;
struct Parameter {
    unsigned id, type, flags, unit;
    float minimum, maximum, step, initial;
    unsigned enumCount;
    const wchar_t* name;
};
struct Profile {
    unsigned width, height, raySteps, iterations, particles, substeps;
    std::uint64_t gpuBytes, cpuBytes;
};
struct Definition {
    unsigned id, family, revision, flags;
    const char* key;
    const wchar_t* name;
    const Parameter* parameters;
    unsigned parameterCount, paletteParameter;
    std::array<const wchar_t*, 3> palettes;
    std::array<Profile, 3> profiles;
    const std::atomic<bool>* available = nullptr;
};
const Definition* Find(unsigned id, bool includePlanned = false) noexcept;
const Definition* At(unsigned availableIndex) noexcept;
unsigned Count() noexcept;
unsigned PlannedCount() noexcept;
ZPEffectCatalogInfo CatalogInfo() noexcept;
HRESULT CopyName(const wchar_t* source, WCHAR* output, unsigned capacity, unsigned* required) noexcept;
} // namespace zp::effects
