#pragma once
#include "analysis/Features.h"
#include <algorithm>
namespace zp::analysis {
// A render-ahead frame must not freeze an old analysis window while the
// decoder/analyzer is still catching up. Only the video worker waits, and only
// until its existing preparation deadline. Unsupported audio keeps animating.
inline bool AwaitFeatureWindow(const Features& f, std::int64_t frameTime,
                               std::int64_t streamTime, std::int64_t preparation) noexcept {
    if (f.mode != Mode::Real && f.mode != Mode::Inactive && f.mode != Mode::Starved)
        return false;
    constexpr double hop = double(HopSize) * 10000000 / FeatureRate;
    const double age = double(frameTime) - double(f.analyzedThrough);
    const double lead = double(frameTime) - double(streamTime);
    return age > hop * 1.5 && lead > double(std::clamp<std::int64_t>(preparation, 166667, 1000000));
}
} // namespace zp::analysis
