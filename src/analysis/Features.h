#pragma once
#include <array>
#include <cstdint>
namespace zp::analysis {
inline constexpr unsigned FeatureRate = 48000, FftSize = 2048, HopSize = 512;
enum class Mode : std::uint32_t { Inactive, Real, Unsupported, Untimed, Starved, Overloaded };
struct Features {
    std::int64_t time = 0;
    std::int64_t analyzedThrough = 0;
    std::uint64_t epoch = 0;
    std::uint64_t generation = 0;
    Mode mode = Mode::Inactive;
    float rmsLeft = 0, rmsRight = 0, peak = 0, bass = 0, mid = 0, treble = 0;
    float onset = 0, spread = 0, lfe = 0, realBlend = 0;
    bool silence = false;
    std::array<float, 32> bands{};
    std::array<float, 128> left{}, right{};
};
Features Synthetic(std::int64_t time, std::uint64_t seed) noexcept;
Features Blend(const Features& real, const Features& synthetic, float amount) noexcept;
class FeatureSmoother {
  public:
    Features Apply(const Features& input) noexcept;
    void Reset() noexcept { initialized_ = false; }

  private:
    Features last_{};
    Mode mode_ = Mode::Inactive;
    std::uint64_t epoch_ = 0;
    float transitionRemaining_ = 0;
    bool initialized_ = false;
};
} // namespace zp::analysis
