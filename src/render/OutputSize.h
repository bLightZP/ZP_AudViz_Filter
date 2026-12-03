#pragma once
#include <cstdint>
namespace zp {
struct OutputSize {
    std::uint32_t width, height;
};
inline OutputSize FitWithin(std::uint32_t width, std::uint32_t height,
                            std::uint32_t maxWidth, std::uint32_t maxHeight) noexcept {
    if (width <= maxWidth && height <= maxHeight)
        return {width, height};
    if (static_cast<std::uint64_t>(width) * maxHeight > static_cast<std::uint64_t>(height) * maxWidth) {
        const auto scaled = static_cast<std::uint32_t>(static_cast<std::uint64_t>(height) * maxWidth / width);
        return {maxWidth, scaled ? scaled : 1u};
    }
    const auto scaled = static_cast<std::uint32_t>(static_cast<std::uint64_t>(width) * maxHeight / height);
    return {scaled ? scaled : 1u, maxHeight};
}
// Rotate the limit for portrait output and keep smaller pictures at native size.
inline OutputSize FitOutput(std::uint32_t width, std::uint32_t height, std::uint32_t limit) noexcept {
    const auto longSide = limit == 2160 ? 3840u : 2560u;
    const auto shortSide = limit == 2160 ? 2160u : 1440u;
    return width < height ? FitWithin(width, height, shortSide, longSide)
                          : FitWithin(width, height, longSide, shortSide);
}
inline OutputSize CpuOutputSize(std::uint32_t width, std::uint32_t height,
                                std::uint32_t viewportWidth, std::uint32_t viewportHeight) noexcept {
    const auto maxWidth = width < height ? 360u : 640u;
    const auto maxHeight = width < height ? 640u : 360u;
    return FitWithin(width, height, viewportWidth < maxWidth ? viewportWidth : maxWidth,
                     viewportHeight < maxHeight ? viewportHeight : maxHeight);
}
} // namespace zp
