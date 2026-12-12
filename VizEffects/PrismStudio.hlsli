// Shared optics for the twelve scenes. All distances are in picture space.
// Keep signed fields until the last step so coverage is antialiased at any size.
#include "OpticalHistory.hlsli"
#include "TransientMarks.hlsli"

static const float PI = 3.14159265, TAU = 6.28318531;
float2 plane(float2 uv) {
    return (uv - .5) * float2(viewport.z, -1) * 2;
}
float2 dir(float a) { return float2(cos(a), sin(a)); }
float sq(float x) { return x * x; }
float ink(float d) {
    float width = max(.00008, .55 * fwidth(d));
    return 1 - smoothstep(-width, width, d);
}
float stroke(float d, float w) {
    float aa = max(.00008, .55 * fwidth(d));
    return 1 - smoothstep(w - aa, w + aa, abs(d));
}
// One octave of smooth, repeatable randomness, without a sine hash's precision loss.
float dust(float2 p) {
    float3 v = frac(p.xyx * float3(.1031, .1030, .0973));
    v += dot(v, v.yzx + 33.33);
    return frac((v.x + v.y) * v.z);
}
float silk(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(dust(i), dust(i + float2(1,0)), f.x),
                lerp(dust(i + float2(0,1)), dust(i + 1), f.x), f.y);
}
// Smooth palette interpolation. 'turns' is unbounded and can track a music phase.
float3 spectrum(float turns) {
    float3 v = .5 + .5 * cos(TAU * (turns + float3(0, .667, .333)));
    return .012 + v * v;
}
float3 tint(float3 a, float3 b, float3 c) {
    return controls.w < .5 ? a : controls.w < 1.5 ? b : c;
}
float4 develop(float3 light) {
    // A soft shoulder retains saturation in the midtones. Only hot highlights go white.
    float3 x = max(0, light * controls.z);
    return float4(sqrt(x / (1 + x)), 1);
}
// Each cell carries one travelling particle. Fade it before crossing the cell edge.
float motes(float2 p, float sharpness) {
    float2 cell = floor(p);
    float2 f = frac(p) - .11 - .78 * float2(dust(cell), dust(cell + 17));
    float radius = max(.018, .45 * length(fwidth(p)));
    return exp2(-dot(f,f) / sq(radius * sharpness)) * pow(dust(cell + 3), 5);
}
