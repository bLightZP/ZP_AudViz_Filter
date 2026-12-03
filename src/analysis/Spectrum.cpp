#include "analysis/Spectrum.h"
#include <algorithm>
#include <cmath>
namespace zp::analysis {
namespace {
constexpr double Pi = 3.14159265358979323846;
}
Fft2048::Fft2048() noexcept {
    for (unsigned i = 0; i < FftSize; ++i) {
        unsigned value = i, reverse = 0;
        for (unsigned bit = 0; bit < 11; ++bit) {
            reverse = (reverse << 1) | (value & 1);
            value >>= 1;
        }
        reverse_[i] = static_cast<std::uint16_t>(reverse);
    }
    for (unsigned k = 0; k < roots_.size(); ++k) {
        const auto angle = -2 * Pi * k / FftSize;
        roots_[k] = {static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle))};
    }
}
void Fft2048::Transform(std::array<std::complex<float>, FftSize>& values) const noexcept {
    for (unsigned i = 0; i < FftSize; ++i)
        if (reverse_[i] > i)
            std::swap(values[i], values[reverse_[i]]);
    for (unsigned length = 2; length <= FftSize; length <<= 1) {
        for (unsigned base = 0; base < FftSize; base += length)
            for (unsigned k = 0; k < length / 2; ++k) {
                const auto even = values[base + k];
                const auto odd = values[base + k + length / 2] * roots_[k * FftSize / length];
                values[base + k] = even + odd;
                values[base + k + length / 2] = even - odd;
            }
    }
}
void Resampler::Reset(unsigned rate) noexcept {
    rate_ = std::clamp(rate, 8000u, 384000u);
    taps_ = std::min(MaxTaps, 64 * std::max(1u, (rate_ + FeatureRate - 1) / FeatureRate));
    inputIndex_ = next_ = 0;
    samples_ = {};
    const auto cutoff = 0.45 * std::min(1.0, static_cast<double>(FeatureRate) / rate_);
    for (unsigned phase = 0; phase < Phases; ++phase) {
        double total = 0;
        for (unsigned k = 0; k < taps_; ++k) {
            const auto x = 2 * cutoff * (k + static_cast<double>(phase) / Phases - (taps_ - 1) * 0.5);
            const auto sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(Pi * x) / (Pi * x);
            const auto window =
                0.42 - 0.5 * std::cos(2 * Pi * k / (taps_ - 1)) + 0.08 * std::cos(4 * Pi * k / (taps_ - 1));
            coefficients_[phase][k] = static_cast<float>(2 * cutoff * sinc * window);
            total += coefficients_[phase][k];
        }
        for (unsigned k = 0; k < taps_; ++k)
            coefficients_[phase][k] = static_cast<float>(coefficients_[phase][k] / total);
    }
}
Spectrum::Spectrum() noexcept {
    for (unsigned n = 0; n < FftSize; ++n)
        window_[n] = static_cast<float>(0.5 - 0.5 * std::cos(2 * Pi * n / FftSize));
    for (unsigned k = 0; k < bandIndex_.size(); ++k) {
        const auto hz = static_cast<double>(k) * FeatureRate / FftSize;
        bandIndex_[k] =
            hz < 35 || hz > 18000
                ? -1
                : static_cast<int>(
                      std::min(31u, static_cast<unsigned>(std::log(hz / 35) / std::log(18000.0 / 35) * 32)));
    }
}
void Spectrum::Reset() noexcept {
    samples_ = {};
    previous_ = {};
    count_ = 0;
    bass_ = mid_ = treble_ = onset_ = 0;
}
bool Spectrum::Push(StereoSample sample, std::int64_t pts, Features& result) noexcept {
    samples_[count_ % FftSize] = sample;
    ++count_;
    if (count_ < FftSize || (count_ - FftSize) % HopSize)
        return false;
    Compute(pts, result);
    return true;
}
void Spectrum::Compute(std::int64_t pts, Features& f) noexcept {
    f = {};
    f.time = f.analyzedThrough = pts;
    f.mode = Mode::Real;
    f.realBlend = 1;
    double sumL = 0, sumR = 0, midSquare = 0, sideSquare = 0, lfeSquare = 0;
    for (unsigned n = 0; n < FftSize; ++n) {
        const auto& sample = samples_[(count_ + n) % FftSize];
        const auto window = window_[n];
        left_[n] = {sample.left * window, 0};
        right_[n] = {sample.right * window, 0};
        sumL += sample.left * sample.left;
        sumR += sample.right * sample.right;
        midSquare += (sample.left + sample.right) * (sample.left + sample.right) * 0.25;
        sideSquare += (sample.left - sample.right) * (sample.left - sample.right) * 0.25;
        lfeSquare += sample.lfe * sample.lfe;
        f.peak = std::max(f.peak, std::max(std::abs(sample.left), std::abs(sample.right)));
        f.left[n / 16] += sample.left / 16;
        f.right[n / 16] += sample.right / 16;
    }
    f.rmsLeft = static_cast<float>(std::sqrt(sumL / FftSize));
    f.rmsRight = static_cast<float>(std::sqrt(sumR / FftSize));
    f.lfe = static_cast<float>(std::sqrt(lfeSquare / FftSize));
    f.spread =
        static_cast<float>(std::sqrt(sideSquare) / (std::sqrt(midSquare) + std::sqrt(sideSquare) + 1e-12));
    f.silence = f.rmsLeft + f.rmsRight < 1e-5f;
    fft_.Transform(left_);
    fft_.Transform(right_);
    double bass = 0, mid = 0, treble = 0;
    for (unsigned k = 1; k < FftSize / 2; ++k) {
        const auto hz = static_cast<double>(k) * FeatureRate / FftSize;
        if (bandIndex_[k] < 0)
            continue;
        const auto power = (std::norm(left_[k]) + std::norm(right_[k])) / (FftSize * FftSize * 0.375);
        const auto band = static_cast<unsigned>(bandIndex_[k]);
        f.bands[band] += static_cast<float>(power);
        if (hz < 250)
            bass += power;
        else if (hz < 4000)
            mid += power;
        else
            treble += power;
    }
    float flux = 0;
    for (unsigned i = 0; i < f.bands.size(); ++i) {
        f.bands[i] = std::sqrt(f.bands[i]);
        flux += std::max(0.0f, f.bands[i] - previous_[i]);
        previous_[i] = f.bands[i];
    }
    const auto follow = [](float old, float value) {
        const auto tau = value > old ? 0.025 : 0.24;
        return old + static_cast<float>(1 - std::exp(-static_cast<double>(HopSize) / FeatureRate / tau)) *
                         (value - old);
    };
    f.bass = bass_ = follow(bass_, static_cast<float>(std::sqrt(bass)));
    f.mid = mid_ = follow(mid_, static_cast<float>(std::sqrt(mid)));
    f.treble = treble_ = follow(treble_, static_cast<float>(std::sqrt(treble)));
    f.onset = onset_ = std::max(std::min(1.0f, flux * 4), onset_ * 0.92f);
}
Features Synthetic(std::int64_t pts, std::uint64_t seed) noexcept {
    Features f;
    f.time = pts;
    f.mode = Mode::Starved;
    const auto time = pts / 10000000.0, phase = static_cast<double>(seed % 65521) / 65521 * 2 * Pi;
    f.bass = static_cast<float>(0.10 + 0.20 * std::pow(0.5 + 0.5 * std::sin(time * 1.7 + phase), 4));
    f.mid = static_cast<float>(0.12 + 0.10 * std::sin(time * 0.73 + phase));
    f.treble = static_cast<float>(0.07 + 0.05 * std::sin(time * 0.43 + 2 + phase));
    f.onset = static_cast<float>(0.35 * std::pow(0.5 + 0.5 * std::sin(time * 1.7 + phase), 12));
    f.spread = static_cast<float>(0.35 + 0.2 * std::sin(time * 0.17));
    f.rmsLeft = f.rmsRight = f.mid;
    f.peak = 0.5f;
    for (unsigned i = 0; i < f.bands.size(); ++i)
        f.bands[i] = static_cast<float>(0.04 * (1 + std::sin(phase + time * (0.3 + i * 0.011) + i * 0.71)));
    for (unsigned i = 0; i < f.left.size(); ++i) {
        const auto x = static_cast<double>(i) / (f.left.size() - 1);
        f.left[i] = static_cast<float>((0.15 + f.bass) * std::sin(x * 4 * Pi + time * 1.3) +
                                       0.06 * std::sin(x * 19 * Pi - time * 0.7));
        f.right[i] = static_cast<float>((0.15 + f.bass) * std::sin(x * 4 * Pi + time * 1.3 + f.spread) +
                                        0.06 * std::sin(x * 23 * Pi + time * 0.8));
    }
    return f;
}
Features Blend(const Features& real, const Features& synthetic, float amount) noexcept {
    amount = std::clamp(amount, 0.0f, 1.0f);
    Features result = real;
    result.time = synthetic.time;
    result.realBlend = amount;
    result.silence = real.silence && amount > 0.999f;
    const auto mix = [amount](float a, float b) { return b + (a - b) * amount; };
    result.rmsLeft = mix(real.rmsLeft, synthetic.rmsLeft);
    result.rmsRight = mix(real.rmsRight, synthetic.rmsRight);
    result.peak = mix(real.peak, synthetic.peak);
    result.bass = mix(real.bass, synthetic.bass);
    result.mid = mix(real.mid, synthetic.mid);
    result.treble = mix(real.treble, synthetic.treble);
    result.onset = mix(real.onset, synthetic.onset);
    result.spread = mix(real.spread, synthetic.spread);
    result.lfe = real.lfe * amount;
    for (unsigned i = 0; i < result.left.size(); ++i) {
        result.left[i] = mix(real.left[i], synthetic.left[i]);
        result.right[i] = mix(real.right[i], synthetic.right[i]);
    }
    for (unsigned i = 0; i < result.bands.size(); ++i)
        result.bands[i] = mix(real.bands[i], synthetic.bands[i]);
    return result;
}
Features FeatureSmoother::Apply(const Features& input) noexcept {
    if (!initialized_ || input.time < last_.time) {
        initialized_ = true;
        last_ = input;
        mode_ = input.mode;
        epoch_ = input.epoch;
        transitionRemaining_ = 0;
        return last_;
    }
    const auto seconds = std::clamp((static_cast<double>(input.time) - last_.time) / 10000000, 0.0, 0.1);
    if (input.mode != mode_ || input.epoch != epoch_)
        transitionRemaining_ = 0.4f;
    mode_ = input.mode;
    epoch_ = input.epoch;
    const auto tau = transitionRemaining_ > 0 ? 0.12 : input.peak > last_.peak ? 0.025 : 0.10;
    const auto amount = static_cast<float>(1 - std::exp(-seconds / tau));
    auto result = Blend(input, last_, amount);
    // A shared peak-based follower obscured a new frequency attack whenever
    // another range was falling. Keep transitions soft, but track each band
    // independently during uninterrupted real audio.
    if (transitionRemaining_ <= 0 && input.mode == Mode::Real) {
        const auto transient = [seconds](float previous, float current) {
            if (!std::isfinite(current)) current = 0;
            if (!std::isfinite(previous)) previous = 0;
            const double tau = current > previous ? .006 : .045;
            return previous + float(1 - std::exp(-seconds / tau)) * (current - previous);
        };
        for (unsigned i = 0; i < 32; ++i)
            result.bands[i] = transient(last_.bands[i], input.bands[i]);
        result.onset = transient(last_.onset, input.onset);
        result.left = input.left;
        result.right = input.right;
    }
    result.time = input.time;
    result.realBlend = last_.realBlend + amount * (input.realBlend - last_.realBlend);
    result.silence = input.silence && result.realBlend > 0.999f && result.rmsLeft + result.rmsRight < 1e-5f;
    transitionRemaining_ = std::max(0.0f, transitionRemaining_ - static_cast<float>(seconds));
    last_ = result;
    return result;
}
} // namespace zp::analysis
