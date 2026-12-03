#include "render/CpuScene.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace zp {
namespace {
Color Clamp(Color c) noexcept {
    return {std::clamp(c.r, 0.0f, 3.5f), std::clamp(c.g, 0.0f, 3.5f), std::clamp(c.b, 0.0f, 3.5f)};
}
Color Bright(Color c) noexcept {
    return {std::max(0.0f, c.r - 0.28f), std::max(0.0f, c.g - 0.28f), std::max(0.0f, c.b - 0.28f)};
}
std::uint32_t PixelMix(std::uint32_t a, std::uint32_t b, unsigned w) noexcept {
    const auto rb = ((((a & 0x00ff00ffu) * (256 - w) + (b & 0x00ff00ffu) * w) >> 8) & 0x00ff00ffu);
    const auto g = ((((a & 0x0000ff00u) * (256 - w) + (b & 0x0000ff00u) * w) >> 8) & 0x0000ff00u);
    return 0xff000000u | rb | g;
}
} // namespace
HRESULT CpuScene::Initialize(const ZPAudVizConfiguration& c, SceneTuning tuning) noexcept {
    width_ = height_ = 0;
    if (!c.width || !c.height || c.width > 16384 || c.height > 16384 || !c.viewportWidth || !c.viewportHeight)
        return E_INVALIDARG;
    try {
        width_ = c.width;
        height_ = c.height;
        seed_ = c.seed;
        tuning_ = tuning;
        const auto maxW = std::min(c.viewportWidth, width_ < height_ ? 360u : 640u);
        const auto maxH = std::min(c.viewportHeight, width_ < height_ ? 640u : 360u);
        const auto scale =
            std::min({1.0, static_cast<double>(maxW) / width_, static_cast<double>(maxH) / height_});
        smallWidth_ = std::max(1u, static_cast<unsigned>(width_ * scale));
        smallHeight_ = std::max(1u, static_cast<unsigned>(height_ * scale));
        const auto size = static_cast<std::size_t>(smallWidth_) * smallHeight_;
        for (auto& f : flow_)
            f.assign(size, {});
        emission_.resize(size);
        bloomX_.resize(size);
        bloomY_.resize(size);
        pixels_.resize(size);
        columns_.resize(smallWidth_);
        xValues_.resize(smallWidth_);
        yValues_.resize(smallHeight_);
        row0_.resize(width_);
        row1_.resize(width_);
        xMap_.resize(width_);
        yMap_.resize(height_);
        const auto map = [](unsigned value, unsigned output, unsigned input) {
            const auto point = (value + 0.5) * input / output - 0.5;
            const auto first = static_cast<int>(std::floor(point));
            return Interpolation{static_cast<unsigned>(std::clamp(first, 0, static_cast<int>(input) - 1)),
                                 static_cast<unsigned>(std::clamp(first + 1, 0, static_cast<int>(input) - 1)),
                                 static_cast<unsigned>(std::clamp((point - first) * 256, 0.0, 255.0))};
        };
        for (unsigned x = 0; x < width_; ++x)
            xMap_[x] = map(x, width_, smallWidth_);
        for (unsigned y = 0; y < height_; ++y)
            yMap_[y] = map(y, height_, smallHeight_);
        for (unsigned i = 0; i < tone_.size(); ++i)
            tone_[i] = static_cast<BYTE>(
                std::pow(static_cast<double>(i) / (tone_.size() - 1), 1.0 / 2.2) * 255 + 0.5);
        initializedFrame_ = false;
        current_ = 0;
        return S_OK;
    } catch (...) {
        width_ = height_ = 0;
        return E_OUTOFMEMORY;
    }
}
Color CpuScene::Sample(const std::vector<Color>& pixels, float u, float v) const noexcept {
    const auto x = u * smallWidth_ - 0.5f, y = v * smallHeight_ - 0.5f;
    const auto ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const auto x0 = static_cast<unsigned>(std::clamp(ix, 0, static_cast<int>(smallWidth_) - 1));
    const auto x1 = static_cast<unsigned>(std::clamp(ix + 1, 0, static_cast<int>(smallWidth_) - 1));
    const auto y0 = static_cast<unsigned>(std::clamp(iy, 0, static_cast<int>(smallHeight_) - 1));
    const auto y1 = static_cast<unsigned>(std::clamp(iy + 1, 0, static_cast<int>(smallHeight_) - 1));
    const auto a = pixels[static_cast<std::size_t>(y0) * smallWidth_ + x0] * (1 - (x - ix)) +
                   pixels[static_cast<std::size_t>(y0) * smallWidth_ + x1] * (x - ix);
    const auto b = pixels[static_cast<std::size_t>(y1) * smallWidth_ + x0] * (1 - (x - ix)) +
                   pixels[static_cast<std::size_t>(y1) * smallWidth_ + x1] * (x - ix);
    return a * (1 - (y - iy)) + b * (y - iy);
}
void CpuScene::Expand(unsigned sourceY, std::vector<std::uint32_t>& row) noexcept {
    const auto offset = static_cast<std::size_t>(sourceY) * smallWidth_;
    for (unsigned x = 0; x < width_; ++x) {
        const auto& map = xMap_[x];
        row[x] = PixelMix(pixels_[offset + map.first], pixels_[offset + map.second], map.weight);
    }
}
void CpuScene::Render(std::int64_t time, BYTE* destination, unsigned stride, bool bottomUp,
                      const analysis::Features& features, std::uint64_t generation) noexcept {
    if (!destination || !width_ || stride < width_ * 4)
        return;
    const auto elapsed = (static_cast<double>(time) - previousTime_) / 10000000;
    const bool reset = !initializedFrame_ || generation != generation_ || elapsed < 0 || elapsed > 0.25;
    if (reset)
        for (auto& f : flow_)
            std::fill(f.begin(), f.end(), Color{});
    const auto dt = static_cast<float>(reset ? 1.0 / 15 : elapsed);
    const auto frame =
        MakeSceneFrame(width_, height_, smallWidth_, smallHeight_, time, dt, seed_, features, tuning_, music_, reset);
    for (unsigned x = 0; x < smallWidth_; ++x) {
        const auto u = (x + 0.5f) / smallWidth_, p = u * 2 - 1, world = p * frame.geometry[0];
        columns_[x] = SceneColumn(u, frame);
        xValues_[x] = {std::sin(p * 5 - frame.phase[1]), std::cos(p * 4 + frame.phase[1]),
                       std::sin(world * 1.1f + frame.motion[0]), std::cos(world * 1.1f + frame.motion[0])};
    }
    for (unsigned y = 0; y < smallHeight_; ++y) {
        const auto p = (y + 0.5f) / smallHeight_ * 2 - 1;
        yValues_[y] = {std::sin(p * 4 + frame.phase[0]), std::cos(p * 5 + frame.phase[0]), std::cos(p * 0.8f),
                       std::sin(p * 0.8f)};
    }
    const auto decay = std::exp(-frame.geometry[1] * 0.85f),
               speed = frame.geometry[1] * (.042f + .13f * frame.articulation[0]);
    const auto next = 1 - current_;
    for (unsigned y = 0; y < smallHeight_; ++y)
        for (unsigned x = 0; x < smallWidth_; ++x) {
            const auto u = (x + 0.5f) / smallWidth_, v = (y + 0.5f) / smallHeight_;
            const auto index = static_cast<std::size_t>(y) * smallWidth_ + x;
            const auto light = RibbonLight(columns_[x], v, frame);
            emission_[index] = light;
            const auto dx =
                speed * (yValues_[y][0] + 0.35f * xValues_[x][0]) / std::max(0.5f, frame.geometry[0]);
            const auto dy = speed * (-xValues_[x][1] + 0.35f * yValues_[y][1]);
            const auto damping = frame.geometry[1] * 8 * (1 - SceneEdge(u, v));
            flow_[next][index] = Clamp(Sample(flow_[current_], u + dx, v + dy) *
                                           (decay / (1 + damping + 0.5f * damping * damping)) +
                                       light * ((1 - decay) * 0.85f));
        }
    const float weights[5] = {0.05f, 0.24f, 0.42f, 0.24f, 0.05f};
    for (unsigned y = 0; y < smallHeight_; ++y)
        for (unsigned x = 0; x < smallWidth_; ++x) {
            Color sum;
            for (int k = -2; k <= 2; ++k) {
                const auto sx = static_cast<unsigned>(
                    std::clamp(static_cast<int>(x) + k, 0, static_cast<int>(smallWidth_) - 1));
                sum = sum +
                      Bright(flow_[next][static_cast<std::size_t>(y) * smallWidth_ + sx]) * weights[k + 2];
            }
            bloomX_[static_cast<std::size_t>(y) * smallWidth_ + x] = sum;
        }
    const auto encode = [&](float value) {
        const auto mapped = std::max(0.0f, value) / (1 + std::max(0.0f, value));
        return static_cast<std::uint32_t>(
            tone_[std::min(16383u, static_cast<unsigned>(mapped * 16383 + 0.5f))]);
    };
    for (unsigned y = 0; y < smallHeight_; ++y)
        for (unsigned x = 0; x < smallWidth_; ++x) {
            Color sum;
            for (int k = -2; k <= 2; ++k) {
                const auto sy = static_cast<unsigned>(
                    std::clamp(static_cast<int>(y) + k, 0, static_cast<int>(smallHeight_) - 1));
                sum = sum + bloomX_[static_cast<std::size_t>(sy) * smallWidth_ + x] * weights[k + 2];
            }
            const auto index = static_cast<std::size_t>(y) * smallWidth_ + x;
            bloomY_[index] = sum;
            const auto u = (x + 0.5f) / smallWidth_, v = (y + 0.5f) / smallHeight_,
                       px = (u * 2 - 1) * frame.geometry[0], py = v * 2 - 1;
            const auto gradient = u * 0.3f + v * 0.7f;
            auto background =
                Color{0.0014f, 0.003f, 0.008f} * (1 - gradient) + Color{0.0022f, 0.006f, 0.014f} * gradient;
            const auto atmosphere = std::max(0.0f, 1 - 0.18f * px * px - 0.65f * py * py) * SceneEdge(u, v);
            const auto field =
                0.5f + 0.5f * (xValues_[x][2] * yValues_[y][2] + xValues_[x][3] * yValues_[y][3]);
            background = background + Color{0.006f, 0.011f, 0.025f} * (atmosphere * field);
            const float mx = std::min(u, 1-u) * frame.geometry[0], my = std::min(v, 1-v);
            const float corner = std::clamp((mx*mx + my*my - .0025f) / .0119f, 0.f, 1.f);
            const float falloff = corner*corner * (3-2*corner);
            const auto radiance = background +
                (emission_[index] * .78f + flow_[next][index] * .95f + sum * .60f) * falloff;
            pixels_[index] =
                0xff000000u | (encode(radiance.r) << 16) | (encode(radiance.g) << 8) | encode(radiance.b);
        }
    unsigned cached0 = UINT32_MAX, cached1 = UINT32_MAX;
    for (unsigned y = 0; y < height_; ++y) {
        const auto& map = yMap_[y];
        if (cached0 != map.first || cached1 != map.second) {
            Expand(map.first, row0_);
            Expand(map.second, row1_);
            cached0 = map.first;
            cached1 = map.second;
        }
        auto* target = destination + static_cast<std::size_t>(bottomUp ? height_ - 1 - y : y) * stride;
        for (unsigned x = 0; x < width_; ++x) {
            const auto pixel = PixelMix(row0_[x], row1_[x], map.weight);
            std::memcpy(target + x * 4, &pixel, 4);
        }
        if (stride > width_ * 4)
            std::memset(target + width_ * 4, 0, stride - width_ * 4);
    }
    current_ = next;
    previousTime_ = time;
    generation_ = generation;
    initializedFrame_ = true;
}
} // namespace zp
