#include "analysis/Analyzer.h"
#include <algorithm>
#include <cstring>
namespace zp::analysis {
void Analyzer::Capture(const BYTE* data, std::size_t length, const AudioFormat& format, std::int64_t start,
                       std::int64_t stop, bool timed, std::uint64_t generation) noexcept {
    if (!accepting_)
        return;
    constexpr std::int64_t TimeLimit = 10000000000000000ll;
    if (start < -TimeLimit || start > TimeLimit || stop < -TimeLimit || stop > TimeLimit) {
        timed = false;
        start = stop = 0;
    }
    const auto mode = !format.Supported()       ? Mode::Unsupported
                      : !timed || stop <= start ? Mode::Untimed
                                                : Mode::Real;
    if (!data && length && mode == Mode::Real) {
        ++dropped_;
        return;
    }
    if (!length && mode == Mode::Real)
        return;
    const auto blockLimit =
        mode == Mode::Real
            ? std::min<std::size_t>(BlockBytes,
                                    std::max<std::size_t>(1, format.rate * 15 / 1000) * format.blockAlign)
            : BlockBytes;
    // Sixteen slots cover at most 240 ms and 256 KiB. One upstream call
    // copies at most 64 KiB; excess analysis is discarded, never audio.
    const auto copied = mode == Mode::Real ? std::min({length, BlockBytes * 4, blockLimit * BlockCount}) : 0;
    std::size_t offset = 0;
    do {
        const auto sequence = sequence_.fetch_add(1);
        std::unique_lock<std::mutex> guard(queueMutex_, std::try_to_lock);
        if (!guard || queued_ == BlockCount || !accepting_) {
            ++dropped_;
            return;
        }
        auto& block = blocks_[(read_ + queued_) % BlockCount];
        block.format = format;
        block.generation = generation;
        block.sequence = sequence;
        block.mode = mode;
        block.length = mode == Mode::Real ? std::min(blockLimit, copied - offset) : 0;
        // Scale byte offsets within the authoritative presentation interval, including rate changes.
        const auto duration = static_cast<double>(stop) - start;
        block.start = start + (length ? static_cast<std::int64_t>(duration * offset / length) : 0);
        block.stop =
            start + (length ? static_cast<std::int64_t>(duration * (offset + block.length) / length) : 0);
        if (block.length)
            std::memcpy(block.data.data(), data + offset, block.length);
        ++queued_;
        offset += block.length;
    } while (offset < copied);
    if (copied < length && mode == Mode::Real) {
        ++sequence_;
        ++dropped_;
    }
}
void Analyzer::Reset(const Block& block, bool preserveHistory) noexcept {
    ++epoch_;
    initialized_ = true;
    generation_ = block.generation;
    expectedSequence_ = block.sequence;
    format_ = block.format;
    partialSize_ = 0;
    lastInputTime_ = block.start;
    spectrum_.Reset();
    if (format_.Supported())
        resampler_.Reset(format_.rate);
    mode_ = block.mode;
    transition_ = block.start;
    std::lock_guard<std::mutex> guard(historyMutex_);
    if (!preserveHistory) {
        historySize_ = historyEnd_ = 0;
        last_ = {};
        hasReal_ = false;
    }
}
void Analyzer::Publish(Features features) noexcept {
    std::lock_guard<std::mutex> guard(historyMutex_);
    features.generation = generation_;
    history_[historyEnd_] = features;
    historyEnd_ = (historyEnd_ + 1) % HistoryCount;
    historySize_ = std::min(HistoryCount, historySize_ + 1);
    last_ = features;
    if (features.mode == Mode::Real)
        hasReal_ = true;
}
bool Analyzer::ProcessOne() noexcept {
    Block block;
    {
        std::lock_guard<std::mutex> guard(queueMutex_);
        if (!queued_)
            return false;
        block = blocks_[read_];
        read_ = (read_ + 1) % BlockCount;
        --queued_;
    }
    if (!initialized_ || block.generation != generation_ || block.sequence != expectedSequence_ ||
        block.start < lastInputTime_ - 1000000 || block.start > lastInputTime_ + 1000000)
        Reset(block);
    else if (block.format != format_)
        Reset(block, true);
    expectedSequence_ = block.sequence + 1;
    if (block.mode != mode_) {
        ++epoch_;
        mode_ = block.mode;
        transition_ = block.start;
        partialSize_ = 0;
        spectrum_.Reset();
        if (format_.Supported())
            resampler_.Reset(format_.rate);
    }
    PcmHistory::Block pcm;
    pcm.generation = generation_;
    pcm.epoch = epoch_;
    if (block.mode != Mode::Real) {
        pcm.times[0] = block.start;
        pcm_.Publish(pcm);
        auto event = last_;
        event.epoch = epoch_;
        event.time = block.start;
        event.mode = block.mode;
        event.realBlend =
            hasReal_ ? static_cast<float>(
                           std::clamp(1 - static_cast<double>(block.start - transition_) / 4000000, 0.0, 1.0))
                     : 0;
        Publish(event);
        lastInputTime_ = block.stop;
        return true;
    }
    const auto duration =
        static_cast<double>(block.stop - block.start) / block.length * block.format.blockAlign;
    std::size_t offset = 0;
    while (offset < block.length) {
        if (!partialSize_) {
            partialTime_ =
                block.start + static_cast<std::int64_t>(duration * offset / block.format.blockAlign);
            partialDuration_ = duration;
        }
        const auto bytes = std::min(block.length - offset, block.format.blockAlign - partialSize_);
        std::memcpy(partial_.data() + partialSize_, block.data.data() + offset, bytes);
        partialSize_ += bytes;
        offset += bytes;
        if (partialSize_ == block.format.blockAlign) {
            const auto value = DecodeFrame(block.format, partial_.data());
            partialSize_ = 0;
            resampler_.Push(
                value, partialTime_, partialDuration_, [&](StereoSample sample, std::int64_t pts) {
                    pcm.times[pcm.count] = pts;
                    pcm.samples[2 * pcm.count] = sample.left;
                    pcm.samples[2 * pcm.count + 1] = sample.right;
                    if (++pcm.count == pcm.Capacity) {
                        pcm_.Publish(pcm);
                        pcm.count = 0;
                    }
                    Features features;
                    if (spectrum_.Push(sample, pts, features)) {
                        features.epoch = epoch_;
                        features.realBlend = static_cast<float>(
                            std::clamp(static_cast<double>(pts - transition_) / 4000000, 0.0, 1.0));
                        Publish(features);
                    }
                });
        }
    }
    if (pcm.count) pcm_.Publish(pcm);
    lastInputTime_ = block.stop;
    return true;
}
Features Analyzer::At(std::int64_t pts, std::uint64_t seed, std::uint64_t generation) const noexcept {
    auto synthetic = Synthetic(pts, seed);
    Features selected;
    bool found = false;
    {
        std::lock_guard<std::mutex> guard(historyMutex_);
        for (std::size_t i = 0; i < historySize_; ++i) {
            const auto& record = history_[(historyEnd_ + HistoryCount - 1 - i) % HistoryCount];
            if (record.time <= pts && (!generation || record.generation == generation)) {
                selected = record;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        if (dropped_)
            synthetic.mode = Mode::Overloaded;
        return synthetic;
    }
    auto amount = selected.realBlend;
    if (selected.mode == Mode::Real) {
        const auto age = static_cast<double>(pts) - selected.time;
        if (age > 1500000) {
            amount *=
                static_cast<float>(std::clamp(1 - static_cast<double>(age - 1500000) / 4000000, 0.0, 1.0));
            selected.mode = Mode::Starved;
        }
    } else
        amount *= static_cast<float>(
            std::clamp(1 - (static_cast<double>(pts) - selected.time) / 4000000, 0.0, 1.0));
    return Blend(selected, synthetic, amount);
}
} // namespace zp::analysis
