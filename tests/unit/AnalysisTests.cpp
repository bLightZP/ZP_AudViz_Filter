#include "analysis/Presentation.h"
#include <streams.h>
#include <mmreg.h>
#include "analysis/Analyzer.h"
#include "effects/Conditioning.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>
HINSTANCE g_hInst = nullptr;
namespace {
using namespace zp::analysis;
constexpr double Pi = 3.14159265358979323846;
void Check(bool value, const char* text) {
    if (!value)
        throw std::runtime_error(text);
}
void Near(double actual, double expected, double tolerance, const char* text) {
    if (std::abs(actual - expected) > tolerance || !std::isfinite(actual)) {
        std::fprintf(stderr, "%s: actual %.9f expected %.9f\n", text, actual, expected);
        throw std::runtime_error(text);
    }
}
CMediaType Type(unsigned bits = 16, unsigned channels = 2, unsigned rate = 48000, bool floating = false,
                bool extended = false, unsigned valid = 0, unsigned mask = 0) {
    WAVEFORMATEXTENSIBLE wave{};
    auto& base = wave.Format;
    base.wFormatTag = static_cast<WORD>(extended   ? WAVE_FORMAT_EXTENSIBLE
                                        : floating ? WAVE_FORMAT_IEEE_FLOAT
                                                   : WAVE_FORMAT_PCM);
    base.nChannels = static_cast<WORD>(channels);
    base.nSamplesPerSec = rate;
    base.wBitsPerSample = static_cast<WORD>(bits);
    base.nBlockAlign = static_cast<WORD>(channels * bits / 8);
    base.nAvgBytesPerSec = rate * base.nBlockAlign;
    base.cbSize = extended ? 22 : 0;
    wave.Samples.wValidBitsPerSample = static_cast<WORD>(valid ? valid : bits);
    wave.dwChannelMask = mask;
    wave.SubFormat = floating ? MEDIASUBTYPE_IEEE_FLOAT : MEDIASUBTYPE_PCM;
    CMediaType type;
    type.SetType(&MEDIATYPE_Audio);
    type.SetSubtype(&wave.SubFormat);
    type.SetFormatType(&FORMAT_WaveFormatEx);
    type.SetSampleSize(base.nBlockAlign);
    Check(type.SetFormat(reinterpret_cast<BYTE*>(&wave), extended ? sizeof(wave) : sizeof(base)) != FALSE,
          "fixture format");
    return type;
}
void TimedPcm() {
    auto history = std::make_unique<PcmHistory>();
    PcmHistory::Block block;
    block.generation = block.epoch = 1;
    auto publish = [&](unsigned first, unsigned last) {
        block.count = 0;
        for (auto i = first; i <= last; ++i) {
            block.times[block.count] = i * 200;
            block.samples[2 * block.count] = float(i);
            block.samples[2 * block.count + 1] = -float(i);
            ++block.count;
        }
        history->Publish(block);
    };
    publish(1, 20);
    publish(19, 25);
    publish(31, 40);
    auto pcm = history->At(42 * 200, 1);
    Check(pcm.real && pcm.lastTime == 40 * 200, "PCM history chooses the latest causal sample");
    for (unsigned i = 1; i <= 42; ++i) {
        float expected = (i >= 26 && i <= 30) || i >= 41 ? 0.f : float(i);
        const auto offset = 2 * (PcmWindow::Frames - 43 + i);
        Check(pcm.samples[offset] == expected && pcm.samples[offset + 1] == -expected,
              "stereo packet gaps and overlaps preserve phase");
    }
    Check(!history->At(4000, 2).real, "PCM from other generations is invisible");
    ++block.epoch;
    block.count = 0;
    block.times[0] = 41 * 200;
    history->Publish(block);
    Check(!history->At(42 * 200, 1).real && history->At(40 * 200, 1).real, "unsupported boundary is causal");
}
void Conversion() {
    {
        auto type = Type(8, 1);
        auto format = ParseAudioFormat(type);
        Check(format.Supported(), "unsigned PCM");
        BYTE bytes = 0;
        Near(DecodeFrame(format, &bytes).left, -1, 1e-7, "u8 minimum");
        bytes = 128;
        Near(DecodeFrame(format, &bytes).right, 0, 1e-7, "u8 center");
        bytes = 255;
        Near(DecodeFrame(format, &bytes).left, 127.0 / 128, 1e-7, "u8 maximum");
    }
    for (unsigned bits : {16u, 24u, 32u}) {
        auto type = Type(bits);
        auto format = ParseAudioFormat(type);
        Check(format.Supported(), "signed PCM");
        BYTE bytes[8]{};
        bytes[bits / 8 - 1] = 0x80;
        bytes[bits / 8 * 2 - 1] = 0x40;
        auto value = DecodeFrame(format, bytes);
        Near(value.left, -1, 1e-7, "signed minimum");
        Near(value.right, 0.5, 1e-7, "signed positive");
    }
    for (unsigned bits : {32u, 64u}) {
        auto type = Type(bits, 2, 48000, true);
        auto format = ParseAudioFormat(type);
        BYTE bytes[16]{};
        if (bits == 32) {
            const float values[] = {std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity()};
            std::memcpy(bytes, values, sizeof(values));
        } else {
            const double values[] = {std::numeric_limits<double>::quiet_NaN(),
                                     -std::numeric_limits<double>::infinity()};
            std::memcpy(bytes, values, sizeof(values));
        }
        const auto original = std::vector<BYTE>(bytes, bytes + sizeof(bytes));
        const auto value = DecodeFrame(format, bytes);
        Check(value.left == 0 && value.right == 0, "non-finite floats sanitized");
        Check(std::equal(original.begin(), original.end(), bytes), "source float bytes unchanged");
    }
    {
        auto type = Type(24, 2, 96000, false, true, 20, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
        auto format = ParseAudioFormat(type);
        Check(format.Supported(), "20-in-24 extensible");
        const BYTE bytes[] = {0xf0, 0xff, 0x7f, 0, 0, 0x80};
        const auto value = DecodeFrame(format, bytes);
        Near(value.left, 524287.0 / 524288, 1e-7, "valid-bit packing");
        Near(value.right, -1, 1e-7, "valid-bit sign");
        type.cbFormat = sizeof(WAVEFORMATEXTENSIBLE) - 1;
        Check(!ParseAudioFormat(type).Supported(), "truncated extensible fallback");
    }
    {
        auto type = Type(16, 6, 48000, false, true, 16,
                         SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
                             SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT);
        auto format = ParseAudioFormat(type);
        Check(format.Supported(), "5.1 downmix");
        std::int16_t samples[] = {32767, 32767, 32767, 32767, 32767, 32767};
        const auto value = DecodeFrame(format, reinterpret_cast<const BYTE*>(samples));
        Check(value.left <= 1 && value.right <= 1 && value.lfe > 0.99f, "downmix headroom and LFE");
        auto* wave = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(type.pbFormat);
        wave->dwChannelMask = SPEAKER_FRONT_LEFT;
        Check(!ParseAudioFormat(type).Supported(), "inconsistent channel mask fallback");
    }
    auto opaque = Type();
    opaque.SetSubtype(&MEDIASUBTYPE_DOLBY_AC3);
    Check(!ParseAudioFormat(opaque).Supported(), "encoded subtype stays opaque");
    auto invalid = Type();
    reinterpret_cast<WAVEFORMATEX*>(invalid.pbFormat)->nBlockAlign = 1;
    Check(!ParseAudioFormat(invalid).Supported(), "bad alignment fallback");
}
void Fourier() {
    Fft2048 fft;
    std::array<std::complex<float>, FftSize> original{}, values{};
    std::uint32_t random = 17;
    for (unsigned n = 0; n < FftSize; ++n) {
        random = random * 1664525u + 1013904223u;
        original[n] = {static_cast<float>(std::sin(2 * Pi * 17 * n / FftSize) +
                                          0.25 * std::cos(2 * Pi * 103 * n / FftSize) +
                                          (static_cast<double>(random) / UINT32_MAX - 0.5) * 0.03),
                       0};
    }
    values = original;
    fft.Transform(values);
    for (unsigned k : {0u, 1u, 17u, 103u, 513u, 1023u}) {
        std::complex<double> reference{};
        for (unsigned n = 0; n < FftSize; ++n)
            reference +=
                static_cast<std::complex<double>>(original[n]) * std::polar(1.0, -2 * Pi * k * n / FftSize);
        Near(values[k].real(), reference.real(), 0.003, "FFT real vs direct DFT");
        Near(values[k].imag(), reference.imag(), 0.003, "FFT imaginary vs direct DFT");
    }
    Spectrum spectrum;
    Features features;
    for (unsigned i = 0; i < FeatureRate / 4; ++i) {
        const auto value = static_cast<float>(0.5 * std::sin(2 * Pi * 1200 * i / FeatureRate));
        spectrum.Push({value, -value, 0}, static_cast<std::int64_t>(i) * 10000000 / FeatureRate, features);
    }
    Near(features.rmsLeft, 0.5 / std::sqrt(2), 0.003, "RMS");
    Check(features.mid > 0.34f && features.bass < 0.001f && features.treble < 0.001f, "frequency bands");
    Check(features.spread > 0.99f, "opposite-phase stereo does not cancel spectral energy");
    spectrum.Reset();
    for (unsigned i = 0; i < FftSize; ++i)
        spectrum.Push({}, i, features);
    Check(features.silence && features.mode == Mode::Real && features.rmsLeft == 0,
          "digital silence stays real");
}
void Resampling() {
    for (unsigned rate : {8000u, 44100u, 48000u, 96000u, 192000u, 352800u, 384000u}) {
        auto resampler = std::make_unique<Resampler>();
        resampler->Reset(rate);
        unsigned count = 0, measured = 0;
        double squares = 0;
        for (unsigned i = 0; i < rate / 20; ++i) {
            const auto value = static_cast<float>(0.5 * std::sin(2 * Pi * 1000 * i / rate));
            resampler->Push({value, value, 0}, static_cast<std::int64_t>(i) * 10000000 / rate,
                            10000000.0 / rate, [&](StereoSample output, std::int64_t) {
                                if (count++ > 480) {
                                    squares += output.left * output.left;
                                    ++measured;
                                }
                            });
        }
        Check(count == FeatureRate / 20, "rational resampler output count");
        Near(std::sqrt(squares / measured), 0.5 / std::sqrt(2), 0.008, "resampled tone amplitude");
    }
    auto resampler = std::make_unique<Resampler>();
    resampler->Reset(96000);
    double squares = 0;
    unsigned count = 0;
    for (unsigned i = 0; i < 9600; ++i) {
        const auto value = static_cast<float>(0.5 * std::sin(2 * Pi * 35000 * i / 96000));
        resampler->Push({value, value, 0}, i, 1, [&](StereoSample output, std::int64_t) {
            if (i > 500) {
                squares += output.left * output.left;
                ++count;
            }
        });
    }
    Check(std::sqrt(squares / count) < 0.02, "downsampling suppresses out-of-band aliasing");
}
std::vector<BYTE> Tone(unsigned frames, unsigned rate = 48000) {
    std::vector<BYTE> data(static_cast<std::size_t>(frames) * 4);
    for (unsigned i = 0; i < frames; ++i) {
        const auto value = static_cast<std::int16_t>(std::sin(2 * Pi * 1000 * i / rate) * 16384);
        std::memcpy(data.data() + i * 4, &value, 2);
        std::memcpy(data.data() + i * 4 + 2, &value, 2);
    }
    return data;
}
void Feed(Analyzer& analyzer, const std::vector<BYTE>& data, const AudioFormat& format, unsigned chunk,
          std::int64_t origin = 0, std::uint64_t generation = 1) {
    for (std::size_t offset = 0; offset < data.size();) {
        const auto size = std::min<std::size_t>(chunk, data.size() - offset);
        const auto start =
            origin + static_cast<std::int64_t>(offset) * 10000000 / (format.rate * format.blockAlign);
        const auto stop =
            origin + static_cast<std::int64_t>(offset + size) * 10000000 / (format.rate * format.blockAlign);
        analyzer.Capture(data.data() + offset, size, format, start, stop, true, generation);
        while (analyzer.ProcessOne()) {
        }
        offset += size;
    }
}
void ArticulationTiming() {
    // Exercise PCM -> FFT -> feature smoothing -> shader conditioning. A bass
    // attack must not light the high lane, nor depend on an increasing peak.
    for (unsigned lane = 0; lane < 3; ++lane) {
        const double hz[] = {120, 900, 7000};
        Spectrum spectrum; FeatureSmoother smoother; zp::effects::MusicResponse response;
        Features latest{}; float peak = 0, leakage = 0; double first = -1;
        for (unsigned n = 0; n < 57600; ++n) {
            const double seconds = double(n) / FeatureRate;
            const float amplitude = seconds >= .5 && seconds < .6 ? .26f : .025f;
            const float value = amplitude * float(std::sin(2*Pi*hz[lane]*seconds));
            Features f;
            if(spectrum.Push({value,value,0}, std::int64_t(seconds*10000000), f)) latest=f;
            if(n % 800 || n < FftSize) continue;
            latest.time=std::int64_t(seconds*10000000);
            response.Update(smoother.Apply(latest), 1.0f/60, n < FftSize+800);
            if(seconds >= .5) {
                peak=std::max(peak,response.accents[lane]);
                if(first<0 && response.accents[lane]>(lane==1?.12f:.2f))first=seconds;
                for(unsigned other=0;other<3;++other)
                    if(other!=lane)leakage=std::max(leakage,response.accents[other]);
            }
        }
        Check(peak>(lane==1?.18f:.45f) && first>=.5 && first<=.567, "PCM attack produces a visible accent within 67 ms");
        Check(leakage<.12f, "frequency attack stays in its own articulation lane");
        Check(response.accents[lane]<.025f, "attack releases instead of remaining lit");
    }
    FeatureSmoother smoother;
    Features a{}; a.mode=Mode::Real;a.realBlend=1;a.peak=1;
    smoother.Apply(a);
    a.time=166667;a.peak=.5f;a.bands[25]=.1f;
    const auto b=smoother.Apply(a);
    Check(b.bands[25]>.09f,"band attack stays fast while the overall peak is falling");
}
void HistoryAndQueues() {
    auto type = Type();
    auto format = ParseAudioFormat(type);
    auto data = Tone(48000);
    auto aligned = std::make_unique<Analyzer>();
    auto partial = std::make_unique<Analyzer>();
    Feed(*aligned, data, format, 4096);
    Feed(*partial, data, format, 137);
    auto a = aligned->At(9990000, 1), b = partial->At(9990000, 1);
    Check(a.mode == Mode::Real && b.mode == Mode::Real && a.realBlend > 0.99f, "real analysis history");
    Near(a.rmsLeft, b.rmsLeft, 1e-6, "partial interleaved frames across packets");
    auto beforeFuture = aligned->At(2000000, 1);
    std::vector<BYTE> silence(data.size());
    Feed(*aligned, silence, format, 4096, 10000000);
    auto afterFuture = aligned->At(2000000, 1);
    Near(beforeFuture.rmsLeft, afterFuture.rmsLeft, 1e-7,
         "future analysis cannot replace past presentation features");
    Check(aligned->At(2000000, 1, 2).realBlend == 0,
          "new generation cannot select old features before worker reset");
    Check(aligned->At(2000000, 1, 1).mode == Mode::Real, "matching generation retains valid features");
    auto changedGeneration = std::make_unique<Analyzer>();
    Feed(*changedGeneration, data, format, 4096, 0, 3);
    Check(changedGeneration->At(9990000, 1, 3).mode == Mode::Real,
          "new generation publishes its own history");
    Check(changedGeneration->At(9990000, 1, 2).realBlend == 0, "history cannot cross generation in reverse");
    Check(afterFuture.analyzedThrough <= 2000000, "no future audio in selected features");
    Check(aligned->At(19990000, 1).silence, "analyzed digital silence remains real");
    Check(aligned->At(30000000, 1).mode == Mode::Starved && aligned->At(30000000, 1).realBlend == 0,
          "starvation fades to synthetic");
    AudioFormat unknown;
    partial->Capture(nullptr, 0, unknown, 10000000, 10100000, true, 1);
    while (partial->ProcessOne()) {
    }
    auto transition = partial->At(10000000, 1);
    Check(transition.mode == Mode::Unsupported && transition.realBlend > 0.99f,
          "unsupported transition starts from real features");
    Check(partial->At(14500000, 1).realBlend == 0, "unsupported transition reaches synthetic");
    auto untimed = std::make_unique<Analyzer>();
    untimed->Capture(data.data(), 4096, format, 0, 0, false, 1);
    untimed->ProcessOne();
    Check(untimed->At(0, 1).mode == Mode::Untimed, "missing timestamps have distinct reason");
    auto full = std::make_unique<Analyzer>();
    for (int i = 0; i < 40; ++i)
        full->Capture(data.data(), 4096, format, i * 213333ll, (i + 1) * 213333ll, true, 1);
    Check(full->Dropped() >= 24, "full queue drops analysis");
    unsigned blocks = 0;
    while (full->ProcessOne())
        ++blocks;
    Check(blocks == 16, "queue has fixed capacity");
    full->Stop();
    full->Capture(data.data(), 4096, format, 0, 213333, true, 1);
    Check(!full->ProcessOne(), "stopped analyzer rejects capture");
    const auto x = Synthetic(12345678, 42), y = Synthetic(12345678, 42);
    Check(x.left == y.left && x.bass == y.bass, "deterministic synthetic source");
    auto lowType = Type(8, 1, 8000);
    const auto lowFormat = ParseAudioFormat(lowType);
    auto low = std::make_unique<Analyzer>();
    std::vector<BYTE> lowBytes(8000, 128);
    low->Capture(lowBytes.data(), lowBytes.size(), lowFormat, 0, 10000000, true, 1);
    blocks = 0;
    while (low->ProcessOne())
        ++blocks;
    Check(blocks == 16 && low->Dropped() > 0, "low-rate capture is bounded by duration and bytes");
    Check(low->At(2400000, 1).analyzedThrough <= 2400000, "capture duration cap");
    FeatureSmoother smoother;
    Features real;
    real.mode = Mode::Real;
    real.epoch = 1;
    real.peak = 1;
    real.realBlend = 1;
    smoother.Apply(real);
    auto target = Synthetic(166667, 1);
    target.mode = Mode::Unsupported;
    target.epoch = 2;
    auto smoothed = smoother.Apply(target);
    Check(smoothed.peak > 0.9f && smoothed.peak < 1, "fallback avoids an abrupt feature jump");
    for (int i = 2; i <= 40; ++i) {
        target.time = i * 166667ll;
        smoothed = smoother.Apply(target);
    }
    Check(smoothed.peak < 0.6f && smoothed.peak >= 0.49f, "fallback smoothing settles");
    auto extreme = std::make_unique<Analyzer>();
    extreme->Capture(data.data(), 4096, format, INT64_MIN, INT64_MAX, true, 1);
    extreme->ProcessOne();
    Check(extreme->At(0, 1).mode == Mode::Untimed, "extreme timestamps reject analysis safely");
}
} // namespace
int main() {
    {
        using namespace zp::analysis;
        Features f{};f.mode=Mode::Real;f.time=10000000;f.analyzedThrough=9200000;
        Check(AwaitFeatureWindow(f,10000000,9000000,166667),"future video waits for current analysis");
        Check(!AwaitFeatureWindow(f,10000000,9850000,166667),"video deadline releases stale analysis without blocking audio");
        f.analyzedThrough=9950000;
        Check(!AwaitFeatureWindow(f,10000000,9000000,166667),"fresh causal window renders ahead");
        f.mode=Mode::Unsupported;f.analyzedThrough=0;
        Check(!AwaitFeatureWindow(f,10000000,9000000,166667),"unsupported input continues synthetic animation");
        f.mode=Mode::Real;f.realBlend=1;f.left.fill(.7f);f.right.fill(-.7f);
        FeatureSmoother smoother;smoother.Apply(f);
        f.time+=166667;f.left.fill(-.7f);f.right.fill(.7f);
        auto out=smoother.Apply(f);
        Check(out.left==f.left && out.right==f.right,"waveforms retain current phase and PTS without temporal cancellation");
    }

    try {
        TimedPcm();
        Conversion();
        Fourier();
        Resampling();
        ArticulationTiming();
        HistoryAndQueues();
        std::puts("PASS: conversion, FFT reference, resampling, history, partial frames, fallback and "
                  "bounded queues");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
