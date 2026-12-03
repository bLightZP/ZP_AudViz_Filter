#pragma once
#include "ZPAudViz.h"
#include "render/Scene.h"
#include <vector>
namespace zp {
class CpuScene {
  public:
    HRESULT Initialize(const ZPAudVizConfiguration& config, SceneTuning tuning = {}) noexcept;
    void SetTuning(SceneTuning tuning) noexcept { tuning_ = tuning; }
    void Render(std::int64_t time, BYTE* destination, unsigned stride, bool bottomUp,
                const analysis::Features& features, std::uint64_t generation) noexcept;

  private:
    unsigned width_ = 0, height_ = 0, smallWidth_ = 0, smallHeight_ = 0, current_ = 0;
    std::uint64_t seed_ = 1, generation_ = 0;
    std::int64_t previousTime_ = 0;
    bool initializedFrame_ = false;
    SceneTuning tuning_{};
    effects::MusicResponse music_;
    std::array<std::vector<Color>, 2> flow_;
    std::vector<Color> emission_, bloomX_, bloomY_;
    std::vector<RibbonColumn> columns_;
    std::vector<std::array<float, 4>> xValues_, yValues_;
    std::vector<std::uint32_t> pixels_, row0_, row1_;
    struct Interpolation {
        unsigned first, second, weight;
    };
    std::vector<Interpolation> xMap_, yMap_;
    std::array<BYTE, 16384> tone_{};
    Color Sample(const std::vector<Color>& pixels, float u, float v) const noexcept;
    void Expand(unsigned sourceY, std::vector<std::uint32_t>& row) noexcept;
};
} // namespace zp
