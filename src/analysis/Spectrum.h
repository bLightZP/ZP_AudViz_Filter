#pragma once
#include "analysis/AudioFormat.h"
#include "analysis/Features.h"
#include <array>
#include <algorithm>
#include <complex>
#include <cmath>
namespace zp::analysis {
class Fft2048 {
  public:
    Fft2048() noexcept;
    void Transform(std::array<std::complex<float>, FftSize>& values) const noexcept;

  private:
    std::array<std::uint16_t, FftSize> reverse_{};
    std::array<std::complex<float>, FftSize / 2> roots_{};
};
class Resampler {
  public:
    void Reset(unsigned rate) noexcept;
    template <class Output>
    void Push(StereoSample input, std::int64_t pts, double frameDuration, Output&& output) noexcept {
        samples_[inputIndex_ % MaxTaps] = input;
        while (next_ / FeatureRate <= inputIndex_) {
            const auto fraction = static_cast<double>(next_ % FeatureRate) / FeatureRate;
            const auto phase = std::min(Phases - 1, static_cast<unsigned>(fraction * Phases));
            StereoSample value{};
            for (unsigned k = 0; k < taps_; ++k) {
                if (inputIndex_ < k)
                    break;
                const auto& sample = samples_[(inputIndex_ - k) % MaxTaps];
                const auto weight = coefficients_[phase][k];
                value.left += weight * sample.left;
                value.right += weight * sample.right;
                value.lfe += weight * sample.lfe;
            }
            output(value, pts + static_cast<std::int64_t>(fraction * frameDuration));
            next_ += rate_;
        }
        ++inputIndex_;
    }

  private:
    static constexpr unsigned MaxTaps = 512, Phases = 128;
    std::array<StereoSample, MaxTaps> samples_{};
    std::array<std::array<float, MaxTaps>, Phases> coefficients_{};
    unsigned taps_ = 64;
    unsigned rate_ = FeatureRate;
    std::uint64_t inputIndex_ = 0, next_ = 0;
};
class Spectrum {
  public:
    Spectrum() noexcept;
    void Reset() noexcept;
    bool Push(StereoSample sample, std::int64_t pts, Features& result) noexcept;

  private:
    Fft2048 fft_;
    std::array<StereoSample, FftSize> samples_{};
    std::array<std::complex<float>, FftSize> left_{}, right_{};
    std::array<float, 32> previous_{};
    std::array<float, FftSize> window_{};
    std::array<int, FftSize / 2> bandIndex_{};
    std::uint64_t count_ = 0;
    float bass_ = 0, mid_ = 0, treble_ = 0, onset_ = 0;
    void Compute(std::int64_t pts, Features& result) noexcept;
};
} // namespace zp::analysis
