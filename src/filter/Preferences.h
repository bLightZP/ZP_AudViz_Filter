#pragma once
#include "ZPAudVizSettings.h"
#include "effects/State.h"
#include <vector>

namespace zp::prefs {
inline bool ValidRate(unsigned numerator, unsigned denominator) noexcept {
    return numerator && numerator <= 240000 && denominator && denominator <= 1000000 &&
           numerator >= denominator && numerator <= 240ull * denominator;
}
inline bool ValidLimit(unsigned limit) noexcept {
    return limit == 1440 || limit == 2160;
}
struct Header {
    uint64_t revision{}, startupRevision{}, limitRevision{}, rateRevision{};
    // The reserved word was zero in earlier snapshots. Keep both the layout and default-on behavior.
    uint32_t lastRemoval{}, disableAutoResolution{};
    uint32_t startup = ZP_EFFECT_RIBBON, limit = 1440, num = 60, den = 1;
};
struct Entry {
    effects::Tuning tuning{};
    uint32_t padding{};
    uint64_t qualityRevision{}, valueRevisions[effects::MaxParameters]{};
};
struct Store {
    Header header;
    std::vector<Entry> entries;
    HRESULT Load();
    HRESULT Tuning(unsigned id, Entry& entry) const;
};
struct Startup {
    Header header;
    effects::Tuning tuning;
};
Startup LoadStartup() noexcept;
HRESULT Commit(uint64_t revision, unsigned count, const ZPSettingsEdit* edits, ZPSettingsResult& result,
               const bool* autoResolution = nullptr);
// Legacy cycling remembers the startup ID without broadcasting a forced switch to other graphs.
void Remember(unsigned id, unsigned onlyIfCurrent = 0) noexcept;
} // namespace zp::prefs
