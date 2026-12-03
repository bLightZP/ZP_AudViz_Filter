#pragma once
#include "analysis/Spectrum.h"
#include "analysis/PcmHistory.h"
#include <atomic>
#include <mutex>
namespace zp::analysis {
class Analyzer {
  public:
    // Preallocated queue/history; construct off the upstream streaming thread.
    Analyzer() noexcept = default;
    void Capture(const BYTE* data, std::size_t length, const AudioFormat& format, std::int64_t start,
                 std::int64_t stop, bool timed, std::uint64_t generation) noexcept;
    bool ProcessOne() noexcept; // Single consumer: worker in production, explicit pump in tests.
    Features At(std::int64_t presentationTime, std::uint64_t seed,
                std::uint64_t generation = 0) const noexcept;
    PcmWindow PcmAt(std::int64_t pts, std::uint64_t generation) const noexcept { return pcm_.At(pts, generation); }
    void Stop() noexcept { accepting_ = false; }
    std::uint64_t Dropped() const noexcept { return dropped_; }

  private:
    static constexpr std::size_t BlockBytes = 16384, BlockCount = 16, HistoryCount = 512;
    struct Block {
        std::array<BYTE, BlockBytes> data{};
        AudioFormat format{};
        std::size_t length = 0;
        std::int64_t start = 0, stop = 0;
        std::uint64_t generation = 0, sequence = 0;
        Mode mode = Mode::Starved;
    };
    mutable std::mutex queueMutex_, historyMutex_;
    std::array<Block, BlockCount> blocks_{};
    std::size_t read_ = 0, queued_ = 0;
    std::atomic<bool> accepting_{true};
    std::atomic<std::uint64_t> dropped_{0}, sequence_{0};
    std::array<Features, HistoryCount> history_{};
    std::size_t historyEnd_ = 0, historySize_ = 0;
    AudioFormat format_{};
    Resampler resampler_;
    Spectrum spectrum_;
    PcmHistory pcm_;
    std::array<BYTE, 64> partial_{};
    std::size_t partialSize_ = 0;
    std::int64_t partialTime_ = 0, lastInputTime_ = 0;
    double partialDuration_ = 0;
    std::uint64_t generation_ = 0, expectedSequence_ = 0;
    std::uint64_t epoch_ = 0;
    bool initialized_ = false;
    bool hasReal_ = false;
    Mode mode_ = Mode::Starved;
    std::int64_t transition_ = 0;
    Features last_{};
    void Reset(const Block& block, bool preserveHistory = false) noexcept;
    void Publish(Features features) noexcept;
};
} // namespace zp::analysis
