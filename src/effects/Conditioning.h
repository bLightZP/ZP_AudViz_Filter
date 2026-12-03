#pragma once
#include <algorithm>
#include <cmath>
#include <array>
#include "analysis/Features.h"
namespace zp::effects {
// Visual units, not playback gain. Fixed soft knees preserve quiet/loud contrast;
// there is deliberately no AGC that makes a quiet recording look loud.
class MusicResponse {
  public:
    std::array<float, 4> levels{};
    std::array<float, 32> bands{};
    std::array<float, 3> accents{}; // Independent low/mid/high attacks, not a tempo clock.
    // Per band: age and strength of the latest two independently detected attacks.
    std::array<std::array<float, 4>, 3> strikes{};
    float centroid = 0;
    float energy = 0, punch = 0, drive = 0, onset = 0;
    static float Clean(float v) noexcept { return std::isfinite(v) ? std::clamp(v, 0.0f, 2.0f) : 0; }
    static float Curve(float v, float gain) noexcept { return 1 - std::exp(-Clean(v) * gain); }
    void Update(const analysis::Features& f, float dt, bool reset) noexcept {
        dt = std::isfinite(dt) ? std::clamp(dt, 0.0f, .1f) : 0;
        if (!reset && dt == 0)
            return;
        const float rms = (Clean(f.rmsLeft) + Clean(f.rmsRight)) * .5f;
        // A noise floor is an absolute gate, not a slow follower: silence cannot
        // acquire gain as it continues. Sustained music retains body, not beats.
        const float presence = std::clamp((rms - .002f) / .035f, 0.0f, 1.0f);
        const auto follow = [dt, reset](float old, float target, float attack, float release) {
            return reset ? target : old + (target - old) *
                (1 - std::exp(-dt / (target > old ? attack : release)));
        };
        const float body = Curve(rms, 5.5f) * presence;
        slow_ = follow(slow_, body, .65f, .9f);
        const float flux = Curve(f.onset, 2.5f) * presence;
        fluxFloor_ = follow(fluxFloor_, flux, .5f, .5f);
        // Remove the held onset floor before gating. The old fixed .3/.15 gate
        // could remain disarmed through a whole phrase of compressed music.
        // Flux alone also spikes on gentle piano notes. Weight accents by
        // absolute body and low/high-band presence without classifying genres.
        const float accentWeight = std::min(1.0f, body * 1.4f) *
            (.3f + .7f * std::min(1.0f, Curve(f.bass, 8) * .8f + Curve(f.treble, 32)));
        onset = std::clamp((flux - fluxFloor_ * .94f) * 4.5f, 0.0f, 1.0f) * accentWeight;
        const float attack = std::clamp((body - slow_) * 3.0f * accentWeight + onset * .65f, 0.0f, 1.0f);
        punch = follow(punch, attack, .012f, .12f);
        energy = body;
        drive = follow(drive, body * (.16f + .84f * punch), .055f, .32f);
        // FFT bands have no 240 ms envelope already baked in. Reconstruct the
        // three ranges here to avoid stacking that release with two followers.
        float power[3]{}, spectralWeight = 0, spectralMass = 0;
        for (unsigned i = 0; i < 32; ++i) {
            const float magnitude = Clean(f.bands[i]);
            power[i < 10 ? 0 : i < 24 ? 1 : 2] += magnitude * magnitude;
            spectralWeight += magnitude * (float(i) / 31);
            spectralMass += magnitude;
        }
        const bool spectrum = spectralMass > 1e-6f;
        const float raw[] = {spectrum ? std::sqrt(power[0]) : Clean(f.bass),
                             spectrum ? std::sqrt(power[1]) : Clean(f.mid),
                             spectrum ? std::sqrt(power[2]) : Clean(f.treble)};
        const float gains[] = {8, 12, 32};
        // Harmonic piano/voice attacks should articulate, not kick the whole
        // scene like a broadband drum. This is a continuous timbre weight,
        // not an instrument classifier or loudness normalization.
        const float articulationWeight = .3f + .7f * std::min(1.0f,
            Curve(raw[0],8)*.8f + Curve(raw[2],32));
        for (unsigned i = 0; i < 3; ++i) {
            const float level = Curve(raw[i], gains[i]) * presence;
            // Normalize the positive deviation, never the signal's loudness.
            // Absolute level weighting prevents quiet/noisy input gaining punch.
            const float rise = std::clamp((level - mean_[i] - .018f) /
                std::max(.08f, mean_[i] * .65f), 0.0f, 1.0f);
            const float hit = reset ? 0 : rise * std::sqrt(level) * std::min(1.0f, body * 2) * articulationWeight;
            accents[i] = follow(accents[i], hit, .004f, i == 0 ? .085f : .055f);
            auto& marks = strikes[i];
            if (reset) {
                marks = {8, 0, 8, 0};
                armed_[i] = true;
            } else {
                marks[0] = std::min(8.0f, marks[0] + dt);
                marks[2] = std::min(8.0f, marks[2] + dt);
                if (hit < .07f)
                    armed_[i] = true;
                if (armed_[i] && hit >= .16f && marks[0] >= .16f - .028f * i) {
                    marks = {0, hit, marks[0], marks[1]};
                    armed_[i] = false;
                } else if (marks[0] < .055f) {
                    marks[1] = std::max(marks[1], hit);
                }
            }
            mean_[i] = follow(mean_[i], level, .18f, .35f);
        }
        centroid = follow(centroid, spectralMass > 1e-6f ? spectralWeight / spectralMass : 0, .04f, .12f);
        const float targets[] = {Curve(raw[0] + Clean(f.lfe) * .25f, 8.0f),
                                 Curve(raw[1], 12.0f), Curve(raw[2], 32.0f), body};
        for (unsigned i = 0; i < 4; ++i)
            levels[i] = follow(levels[i], targets[i] * (i == 3 ? 1 : presence), .006f, .075f);
        for (unsigned i = 0; i < 32; ++i)
            bands[i] = follow(bands[i], Curve(f.bands[i], 12.0f + i * .8f) * presence, .005f, .065f);
        onset = std::max(onset, std::max({accents[0], accents[1], accents[2]}));
    }
  private:
    float slow_ = 0, fluxFloor_ = 0;
    std::array<float, 3> mean_{};
    std::array<bool, 3> armed_{};
};

// Separate rising/rearm thresholds prevent jitter near the onset boundary.
// Time is animation time; pausing cannot consume the refractory interval.
class PulseGate {
  public:
    void Update(float onset, float delta, bool reset) noexcept {
        if (reset) {
            age_ = 100;
            armed_ = true;
        } else
            age_ = std::min(100.0f, age_ + (std::isfinite(delta) ? std::clamp(delta, 0.0f, .1f) : 0));
        onset = std::isfinite(onset) ? std::clamp(onset, 0.0f, 2.0f) : 0;
        if (onset < .15f)
            armed_ = true;
        if (onset >= .3f && armed_ && age_ >= .18f) {
            age_ = 0;
            armed_ = false;
        }
    }
    float Age() const noexcept { return age_; }
    float Value() const noexcept { return std::exp(-age_ * 5); }

  private:
    float age_ = 100;
    bool armed_ = true;
};
} // namespace zp::effects
