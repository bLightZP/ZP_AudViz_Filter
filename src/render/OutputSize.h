#pragma once
#include <cstdint>
namespace zp {
struct OutputSize {
    std::uint32_t width, height;
};
// Fit within the selected QHD/UHD rectangle, rotating the bound for portrait.
// Never upscale. uint64 intermediates keep extreme monitor metadata bounded.
inline OutputSize FitOutput(std::uint32_t width, std::uint32_t height, std::uint32_t limit) noexcept {
    const auto longSide = limit == 2160 ? 3840u : 2560u;
    const auto shortSide = limit == 2160 ? 2160u : 1440u;
    const auto maxWidth = width < height ? shortSide : longSide;
    const auto maxHeight = width < height ? longSide : shortSide;
    if (width <= maxWidth && height <= maxHeight)
        return {width, height};
    if (static_cast<std::uint64_t>(width) * maxHeight > static_cast<std::uint64_t>(height) * maxWidth) {
        const auto scaled = static_cast<std::uint32_t>(static_cast<std::uint64_t>(height) * maxWidth / width);
        return {maxWidth, scaled ? scaled : 1u};
    }
    const auto scaled = static_cast<std::uint32_t>(static_cast<std::uint64_t>(width) * maxHeight / height);
    return {scaled ? scaled : 1u, maxHeight};
}
} // namespace zp
