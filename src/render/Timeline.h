#pragma once
#include <cstdint>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace zp {
inline std::int64_t PcmDuration(std::uint32_t bytes, std::uint32_t rate, std::uint32_t blockAlign,
                                double playbackRate) noexcept {
    if (!rate || !blockAlign || !std::isfinite(playbackRate) || playbackRate <= 0)
        return 0;
    const auto ticks = static_cast<double>(bytes) * 10000000 / rate / blockAlign / playbackRate;
    return std::isfinite(ticks) && ticks >= 0 && ticks <= 10000000000000000.0
               ? static_cast<std::int64_t>(ticks)
               : 0;
}
inline std::int64_t SaturatingAdd(std::int64_t a, std::int64_t b) noexcept {
    if (b > 0 && a > INT64_MAX - b)
        return INT64_MAX;
    if (b < 0 && a < INT64_MIN - b)
        return INT64_MIN;
    return a + b;
}
inline std::int64_t SaturatingSubtract(std::int64_t a, std::int64_t b) noexcept {
    if (b > 0 && a < INT64_MIN + b)
        return INT64_MIN;
    if (b < 0 && a > INT64_MAX + b)
        return INT64_MAX;
    return a - b;
}
inline std::uint64_t FrameIndex(std::int64_t time, std::uint32_t num, std::uint32_t den) {
    if (!num || num > 240000 || !den || den > 1000000)
        throw std::invalid_argument("frame rate");
    const auto ticks = static_cast<std::uint64_t>(time > 0 ? time : 0);
    const auto period = 10000000ull * den;
    return (ticks / period) * num + (ticks % period) * num / period;
}
// Quotient/remainder decomposition avoids multiplication of a growing frame index.
inline std::int64_t FrameTime(std::uint64_t index, std::uint32_t num, std::uint32_t den) {
    if (!num || !den || den > 1000000)
        throw std::invalid_argument("frame rate");
    const auto period = 10000000ull * den;
    const auto whole = index / num;
    const auto remainder = (index % num) * period / num;
    if (whole > (static_cast<std::uint64_t>(INT64_MAX) - remainder) / period)
        throw std::overflow_error("frame time");
    return static_cast<std::int64_t>(whole * period + remainder);
}
} // namespace zp
