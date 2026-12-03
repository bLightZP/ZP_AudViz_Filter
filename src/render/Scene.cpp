#include "render/Scene.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
namespace zp {
namespace {
constexpr double Pi = 3.14159265358979323846;
float Safe(float value, float low, float high) noexcept {
    return std::isfinite(value) ? std::clamp(value, low, high) : 0;
}
float Smooth(float a, float b, float x) noexcept {
    x = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}
float Wave(const SceneFrame& frame, float u, unsigned channel) noexcept {
    const auto position = std::clamp(u, 0.0f, 1.0f) * 127;
    const auto i = std::min(126u, static_cast<unsigned>(position));
    return frame.waveform[i][channel] +
           (frame.waveform[i + 1][channel] - frame.waveform[i][channel]) * (position - i);
}
Color Mix(Color a, Color b, float t) noexcept {
    return a * (1 - t) + b * t;
}
} // namespace
SceneFrame MakeSceneFrame(unsigned width, unsigned height, unsigned fw, unsigned fh, std::int64_t time,
                          float delta, std::uint64_t seed, const analysis::Features& f,
                          SceneTuning tuning, effects::MusicResponse& music, bool reset) noexcept {
    SceneFrame frame;
    const auto seconds = static_cast<double>(time) / 10000000;
    const auto mixed = (seed ^ (seed >> 32)) * 0x9e3779b97f4a7c15ull - 0x9e3779b97f4a7c15ull;
    const auto seedPhase = static_cast<double>(mixed >> 11) / 9007199254740992.0 * 2 * Pi;
    const auto phase = [&](double speed, double offset) {
        return static_cast<float>(std::remainder(seconds * speed + offset, 2 * Pi));
    };
    frame.geometry = {static_cast<float>(width) / height, Safe(delta, 0, 0.1f), 1.0f / fw, 1.0f / fh};
    frame.phase = {phase(0.18, seedPhase), phase(0.31, seedPhase * 0.7), phase(0.73, 0),
                   phase(0.11, seedPhase * 1.7 + Safe(tuning.palette, -1, 1) * Pi)};
    frame.motion = {phase(0.067, seedPhase), phase(0.049, 1), phase(1.3, 0), phase(0.91, 2)};
    const auto energy = Safe(tuning.energy, 0, 4);
    frame.levels = {1 - std::exp(-energy * (3 * Safe(f.bass, 0, 2) + 1.5f * Safe(f.lfe, 0, 2))),
                    1 - std::exp(-3 * energy * Safe(f.mid, 0, 2)),
                    1 - std::exp(-4 * energy * Safe(f.treble, 0, 2)), Safe(f.onset, 0, 1)};
    frame.stereo = {Safe(f.rmsLeft * energy, 0, 1), Safe(f.rmsRight * energy, 0, 1),
                    Safe(f.peak * energy, 0, 1), Safe(f.spread, 0, 1)};
    frame.view = {static_cast<float>(width), static_cast<float>(height), 1.0f / width, 1.0f / height};
    for (unsigned i = 0; i < 128; ++i)
        frame.waveform[i] = {Safe(f.left[i] * energy, -1, 1), Safe(f.right[i] * energy, -1, 1),
                             1 - std::exp(-4 * energy * Safe(f.bands[i / 4], 0, 2)), 0};
    music.Update(f, delta, reset);
    for (unsigned i = 0; i < 3; ++i) {
        frame.articulation[i] = std::clamp((music.accents[i] + .38f * music.levels[i]) * energy, 0.0f, 1.0f);
        frame.strikes[i] = music.strikes[i];
        frame.strikes[i][1] *= energy;
        frame.strikes[i][3] *= energy;
    }
    return frame;
}
float SceneEdge(float u, float v) noexcept {
    return Smooth(0.025f, 0.12f, u) * Smooth(0.025f, 0.12f, 1 - u) * Smooth(0.025f, 0.12f, v) *
           Smooth(0.025f, 0.12f, 1 - v);
}
RibbonColumn SceneColumn(float u, const SceneFrame& f) noexcept {
    RibbonColumn col;
    const float x = (u * 2 - 1) * std::min(f.geometry[0], 2.5f);
    const auto mark = [](float distance, const std::array<float, 4>& hits, float speed, float width) {
        float value = 0;
        for (unsigned k : {0u, 2u}) {
            const float d = (distance - hits[k] * speed) / width;
            value += hits[k + 1] * std::exp2(-2.3f * hits[k]) / (1 + d * d);
        }
        return value;
    };
    col.beat = mark(std::abs(x), f.strikes[0], 2.8f, .17f);
    const float twist = 2.8f * x + f.phase[1] + .43f * std::sin(f.phase[0]) + .67f * col.beat;
    const float bend = .31f * x + .34f * std::sin(1.34f * x + f.phase[0]);
    const float spread = .24f + .08f * f.stereo[3] + .34f * f.articulation[0];

    col.color[0] = Mix({.012f,.74f,.65f}, {.17f,.18f,1.22f}, .5f + .5f * std::sin(f.phase[3]));
    col.color[1] = Mix({.35f,.009f,.23f}, {1.58f,.24f,.065f}, .5f + .5f * std::cos(f.phase[3]));
    for (unsigned i = 0; i < 2; ++i) {
        const float face = twist + .34f * i;
        col.pitch[i] = 1.11f + .13f * std::cos(twist * .64f + i);
        for (int turn = -2; turn <= 2; ++turn) {
            col.projection[i][turn + 2] = 1.12f + .14f * std::cos(turn*2.f + twist);
            col.mix[i][turn + 2] = .205f * (1 - std::cos(turn*2.18f + twist + i));
        }
        const float samples = .6f * Wave(f,u,i) + .2f * (Wave(f,u-1.f/127,i) + Wave(f,u+1.f/127,i));
        col.center[i] = bend + (i == 0 ? spread : -spread) * std::sin(face)
                             + samples * (.29f + .38f * f.articulation[1]);
        col.width[i] = .035f + .14f * std::abs(std::cos(face)) + .044f * f.articulation[0];
        col.depth[i] = .79f + .21f * (i == 0 ? 1.f : -1.f) * std::cos(twist);
        col.glint[i] = mark(i == 0 ? u : 1-u, f.strikes[2], 1.85f, .047f);
    }
    return col;
}
Color RibbonLight(const RibbonColumn& col, float v, const SceneFrame& frame) noexcept {
    const float y = v * 2 - 1;
    Color color{};
    for (unsigned i = 0; i < 2; ++i) {
        const float offset = y - col.center[i];
        const int turn = std::clamp(int(std::floor(offset / col.pitch[i] + .5f)), -2, 2);
        const float d = (offset - turn*col.pitch[i]) / (col.width[i]*col.projection[i][turn+2]);
        const Color dye = Mix(col.color[i], col.color[1-i],col.mix[i][turn+2]);
        const float silk = std::max(0.f, 1 - d*d);
        // A periodic parabolic crest approximates the woven fibres at CPU recovery resolution.
        const float cycle = d * 4.4563f;
        const float lane = std::abs(cycle - std::floor(cycle + .5f)) * 2;
        const float fiber = 1 - lane*lane;
        const float rimDistance = std::abs(d) - .89f;
        const float rim = 1 / (1 + 190 * rimDistance * rimDistance);
        const float body = silk * (.10f + .66f*fiber*fiber) * col.depth[i] * (.78f + 1.6f*col.beat);
        const float halo = (.08f + .15f * frame.articulation[0]) / (1 + 6*d*d);
        color = color + dye * (body+halo) + Mix(dye, {.90f,.90f,.64f}, .46f)
            * (rim * (.57f + frame.articulation[2] + 2*col.glint[i]));
    }
    return color;
}
Color SceneBackground(float u, float v, const SceneFrame& f) noexcept {
    const auto gradient = u * 0.3f + v * 0.7f;
    auto color = Mix({0.0014f, 0.003f, 0.008f}, {0.0022f, 0.006f, 0.014f}, gradient);
    const auto x = (u * 2 - 1) * f.geometry[0], y = v * 2 - 1;
    const auto atmosphere = std::max(0.0f, 1 - 0.18f * x * x - 0.65f * y * y) * SceneEdge(u, v);
    const auto field = 0.5f + 0.5f * std::sin(x * 1.1f + y * 0.8f + f.motion[0]);
    return color + Color{0.006f, 0.011f, 0.025f} * (atmosphere * field);
}
std::array<float, 2> FlowOffset(float u, float v, const SceneFrame& f) noexcept {
    const auto x = u * 2 - 1, y = v * 2 - 1;
    const auto speed = .042f + .13f * f.articulation[0];
    const auto dt = f.geometry[1];
    return {dt * speed * (std::sin(y * 4 + f.phase[0]) + 0.35f * std::sin(x * 5 - f.phase[1])) /
                std::max(0.5f, f.geometry[0]),
            dt * speed * (-std::cos(x * 4 + f.phase[1]) + 0.35f * std::cos(y * 5 + f.phase[0]))};
}
std::uint64_t Nanoseconds() noexcept {
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return (now.QuadPart / frequency.QuadPart) * 1000000000ull +
           (now.QuadPart % frequency.QuadPart) * 1000000000ull / frequency.QuadPart;
}
} // namespace zp
