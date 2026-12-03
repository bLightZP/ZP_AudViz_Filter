#pragma once
#include "effects/Conditioning.h"
#include <array>
#include <cstdint>

namespace zp {
struct Color {
    float r = 0, g = 0, b = 0;
    Color operator+(Color x) const noexcept { return {r + x.r, g + x.g, b + x.b}; }
    Color operator*(float x) const noexcept { return {r * x, g * x, b * x}; }
};
struct alignas(16) SceneFrame {
    std::array<float, 4> geometry{}; // aspect, delta seconds, inverse flow size
    std::array<float, 4> phase{}, motion{}, levels{}, stereo{}, view{};
    std::array<std::array<float, 4>, 128> waveform{};
    std::array<float, 4> articulation{};
    std::array<std::array<float, 4>, 3> strikes{};
};
// Internal development controls; deliberately outside the provisional host ABI.
struct SceneTuning {
    float energy = 1, palette = 0;
};
static_assert(sizeof(SceneFrame) == (40 + 128 * 4) * sizeof(float));
SceneFrame MakeSceneFrame(unsigned width, unsigned height, unsigned flowWidth, unsigned flowHeight,
                          std::int64_t time, float delta, std::uint64_t seed,
                          const analysis::Features& features, SceneTuning tuning, effects::MusicResponse& music,
                          bool reset) noexcept;
struct RibbonColumn {
    float center[2]{}, width[2]{}, depth[2]{}, glint[2]{}, beat = 0;
    Color color[2]{};
    float pitch[2]{}, projection[2][5]{}, mix[2][5]{};
};
RibbonColumn SceneColumn(float u, const SceneFrame& frame) noexcept;
Color RibbonLight(const RibbonColumn& column, float v, const SceneFrame& frame) noexcept;
Color SceneBackground(float u, float v, const SceneFrame& frame) noexcept;
std::array<float, 2> FlowOffset(float u, float v, const SceneFrame& frame) noexcept;
float SceneEdge(float u, float v) noexcept;
std::uint64_t Nanoseconds() noexcept;
} // namespace zp
