#pragma once
#include "render/OutputSize.h"
#include <algorithm>
#include <cmath>

namespace zp {
// Render-thread only. Compare the real submission cadence with the graph's
// rational frame indices. A long readback, by itself, is not a missed frame.
class AdaptiveResolution {
  public:
    void ResetWindow() noexcept {
        start_ = frames_ = misses_ = intervals_ = 0;
        pressure_ = 0;
    }

    // A zero result means keep the current format. busyNs excludes input waits,
    // idle time ahead of the clock and downstream Receive/allocator stalls.
    OutputSize Observe(uint64_t index, uint64_t now, uint64_t busyNs, double periodNs,
                       OutputSize current, OutputSize ceiling, bool blocked, bool cpu) noexcept {
        if (!start_ || index <= last_ || now <= start_) {
            ResetWindow();
            start_ = now;
            last_ = index;
            return {};
        }
        const auto elapsed = now - start_;
        const auto span = index - last_;
        last_ = index;
        intervals_ += span;
        ++frames_;
        // A paced renderer may regularly hold buffers even at exactly the right
        // cadence. Don't discard an otherwise healthy recovery window for that.
        if (span > 1 && !blocked) ++misses_;
        // One unusually expensive frame cannot dominate the load estimate.
        pressure_ += std::min(1.0, busyNs / periodNs);
        if (elapsed < 850000000 || frames_ < 4) return {};

        const double periods = elapsed / periodNs;
        const double load = pressure_ / frames_;
        const unsigned side = std::max(current.width, current.height);
        const unsigned maximum = std::max(ceiling.width, ceiling.height);
        unsigned target = side;
        // A changed clock or a burst draining the preroll queue is not overload.
        if (std::abs(periods - double(intervals_)) > std::max(3.0, periods * 0.15)) {
            ResetWindow();
            return {};
        }
        if (misses_ >= 2 && periods > frames_ && load >= 0.70) {
            // Cost tends to follow pixel count. Estimate the linear correction
            // from measured throughput, leaving just 3% of the frame for jitter.
            const double ratio = std::sqrt(0.97 * frames_ / std::max(periods, double(intervals_)));
            const auto floor = std::min(cpu ? 128u : 256u, side);
            target = std::max(floor, unsigned(side * std::max(0.75, ratio)));
            if (target < side) failedSide_ = side;
        } else if (elapsed < 3000000000ull) {
            return {}; // Allow sparse misses to accumulate, require longer stability to grow.
        } else if (misses_ <= 1 && periods <= frames_ * 1.02 && side < maximum && load < 0.88) {
            const double gain = std::min(1.15, std::sqrt(0.93 / std::max(load, 0.01)));
            target = std::min(maximum, unsigned(side * gain));
            // Approach a recently missed size from below. Release this bound
            // when the scene becomes appreciably cheaper.
            if (load < 0.70) failedSide_ = 0;
            if (failedSide_ > side) {
                target = std::min(target, side + (failedSide_ - side) / 2);
                if (target - side < std::max(2u, side / 100)) target = side;
            }
        }
        ResetWindow();
        if (target == side) return {};
        if (target == maximum) return ceiling;
        // Always scale from the original aspect ratio, never from a rounded step.
        const auto minor = std::max(1u, unsigned((uint64_t(std::min(ceiling.width, ceiling.height)) *
                                                 target + maximum / 2) / maximum));
        return ceiling.width >= ceiling.height ? OutputSize{target, minor} : OutputSize{minor, target};
    }

  private:
    uint64_t start_{}, last_{}, frames_{}, misses_{}, intervals_{};
    double pressure_{};
    unsigned failedSide_{};
};
} // namespace zp
