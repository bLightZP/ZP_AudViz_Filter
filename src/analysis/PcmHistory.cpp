#include "analysis/PcmHistory.h"
#include <algorithm>

namespace zp::analysis {
void PcmHistory::Publish(const Block& block) noexcept {
    std::lock_guard lock(mutex_);
    auto& dst = blocks_[end_];
    dst.generation = block.generation;
    dst.epoch = block.epoch;
    dst.count = block.count;
    // Empty blocks are timestamped discontinuity markers.
    std::copy_n(block.times.begin(), std::max(1u, block.count), dst.times.begin());
    std::copy_n(block.samples.begin(), block.count * 2, dst.samples.begin());
    end_ = (end_ + 1) % Slots;
    size_ = std::min(Slots, size_ + 1);
}
PcmWindow PcmHistory::At(std::int64_t pts, std::uint64_t generation) const noexcept {
    PcmWindow result;
    std::lock_guard lock(mutex_);
    unsigned remaining = PcmWindow::Frames;
    std::uint64_t epoch = 0;
    std::int64_t cursor = pts;
    double expected = double(pts);
    for (unsigned n = 0; n < size_ && remaining; ++n) {
        const auto& block = blocks_[(end_ + Slots - 1 - n) % Slots];
        if (block.generation != generation || block.times[0] > cursor)
            continue;
        if (!block.count || (result.real && block.epoch != epoch))
            break;
        auto end = std::upper_bound(block.times.begin(), block.times.begin() + block.count, cursor);
        const auto count = static_cast<unsigned>(end - block.times.begin());
        const bool first = !result.real;
        if (first) {
            result.lastTime = block.times[count - 1];
            const double age = double(pts) - result.lastTime;
            if (age > 200000)
                break;
            result.real = true;
            epoch = block.epoch;
        }
        // Do not slide waveforms forward through missing audio or double-feed
        // overlapping packets. Leave silence in any unfilled part of the window.
        const double ticks = count >= 2 && block.times[count - 1] > block.times[count - 2]
                                 ? double(block.times[count - 1] - block.times[count - 2])
                                 : 10000000.0 / 48000;
        const double gap = std::max(0.0, expected - block.times[count - 1]);
        remaining -= static_cast<unsigned>(std::min<double>(remaining, gap / ticks + (first ? 0.0 : 0.5)));
        const unsigned take = std::min(remaining, count);
        remaining -= take;
        if (!take)
            break;
        std::copy_n(block.samples.data() + 2 * (count - take), 2 * take,
                    result.samples.data() + 2 * remaining);
        cursor = block.times[count - take] - 1;
        expected = double(block.times[count - take]) - ticks;
    }
    return result;
}
} // namespace zp::analysis
