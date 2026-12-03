#pragma once
#include <array>
#include <cstdint>
#include <mutex>

namespace zp::analysis {
struct PcmWindow {
    static constexpr unsigned Frames = 576;
    std::array<float, Frames * 2> samples{};
    std::int64_t lastTime{};
    bool real{};
};

// The analyzer publishes downmixed 48 kHz PCM in batches. Each sample keeps the
// graph timestamp assigned by the resampler, including non-unit segment rates.
class PcmHistory {
  public:
    struct Block {
        static constexpr unsigned Capacity = 256;
        std::array<std::int64_t, Capacity> times;
        std::array<float, Capacity * 2> samples;
        unsigned count = 0;
        std::uint64_t generation{}, epoch{};
    };
    void Publish(const Block& block) noexcept;
    PcmWindow At(std::int64_t pts, std::uint64_t generation) const noexcept;

  private:
    static constexpr unsigned Slots = 256;
    mutable std::mutex mutex_;
    std::array<Block, Slots> blocks_;
    unsigned end_{}, size_{};
};
} // namespace zp::analysis
