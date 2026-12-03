#include "NativeCommon.hlsli"

// Coordinates use half the viewport height so the same optics work in portrait.
float2 opticalPlane(float2 uv) {
    return (uv - .5) * float2(viewport.z, -1) * 2 / controls.x;
}
float3 gradeGlass(float3 c) {
    if (controls.w > 1.5)
        return c.brg;
    if (controls.w > .5)
        return c.gbr;
    return c;
}
float4 exposeGlass(float3 c) {
    c = max(0, gradeGlass(c) * controls.z);
    float peak = max(c.r, max(c.g, c.b));
    return float4(sqrt(c / (.72 + peak)), 1);
}
float filament(float distance, float radius) {
    float q = distance / max(radius, .0001);
    return rcp(1 + q * q);
}
float prismWave(float u) {
    // Smooth the edges of the live sample window when wrapping around a contour.
    float t = frac(u);
    return dot(waveform(t), float2(.55, .45)) * smoothstep(0, .06, min(t, 1 - t));
}
float3 advectedLight(float2 uv, float2 velocity, float3 ink, float fadeRate, float deposit) {
    float dt = viewport.w;
    float2 prev = uv - velocity * dt * float2(.5 / viewport.z, -.5) * controls.x;
    float2 margin = min(prev, 1 - prev);
    float taper = saturate(min(margin.x * grid.x, margin.y * grid.y) * .33);
    float keep = exp(-dt * fadeRate / controls.y);
    float3 past = firstImage.SampleLevel(linearClamp, saturate(prev), 0).rgb;
    return min(8, past * (keep * taper) + ink * ((1 - exp(-dt * deposit))));
}
float3 readLight(float2 uv) {
    return firstImage.SampleLevel(linearClamp, uv, 0).rgb;
}
