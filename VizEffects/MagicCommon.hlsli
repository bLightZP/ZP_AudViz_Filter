#include "NativeCommon.hlsli"
// Shared optics only. Each scene owns its composition and audio mapping.
float3 magicHue(float t) {
    return .08 + .92 * (.5 + .5 * cos(t * (.6 + controls.y * .4) * 6.283185 + controls.w * 1.7 +
                                      float3(0, 2.094395, 4.188790)));
}
float lightThread(float d, float width) {
    float aa = max(fwidth(d), .00035);
    return (1 - smoothstep(width, width + aa, abs(d))) + exp(-abs(d) / max(.001, width * 5)) * .35;
}
float segmentDistance(float2 p, float2 a, float2 b) {
    float2 v = b - a;
    return length(p - a - v * saturate(dot(p - a, v) / max(.00001, dot(v, v))));
}
float2 magicScreen(float2 uv) {
    return (uv - .5) * float2(viewport.z, 1) * 2 / (min(1, viewport.z) * (.8 + controls.x * .2));
}
float3 magicSky(float2 p) {
    return float3(.0004, .0008, .002) + magicHue(.6) * exp(-length(p) * 1.7) * .012 + starField(p, 18) * .12;
}
float signedWave(float u) {
    return dot(waveform(saturate(u)), float2(.5, .5));
}
