// Shared fullscreen vertex, per-frame audio inputs, palette and lighting functions for external effects.
cbuffer Frame : register(b0) {
    float4 viewport, grid, phase, motion, levels, stereo, controls, limits, timing;
    float4 bands[8];
    float4 wave[128];
    float4 historyInfo;
    float4 response;   // energy, punch, rhythmic drive, integrated hue phase
    float4 accents;    // independent low/mid/high attacks, spectral centroid
    float4 strikes[3]; // current and preceding (age, strength) pairs for each range
};
Texture2D<float4> firstImage : register(t0);
Texture2D<float4> secondImage : register(t1);
SamplerState linearClamp : register(s0);
struct Vertex {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};
Vertex vs_main(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}
float hash(float2 p) {
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}
float noise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x), lerp(hash(i + float2(0, 1)), hash(i + 1), f.x),
                f.y);
}
float fbm(float2 p) {
    float a = 0.5, s = 0;
    [unroll] for (uint i = 0; i < 4; i++) {
        s += a * noise(p);
        p = mul(float2x2(1.6, -1.2, 1.2, 1.6), p) + 1.7;
        a *= 0.5;
    }
    return s;
}
float2 rotate(float2 p, float a) {
    float s, c;
    sincos(a, s, c);
    return float2(c * p.x - s * p.y, s * p.x + c * p.y);
}
float band(float x) {
    float p = saturate(x) * 31;
    uint k = min(30, (uint)p);
    return lerp(bands[k / 4][k % 4], bands[(k + 1) / 4][(k + 1) % 4], p - k);
}
float2 waveform(float t) {
    float f = saturate(t) * 127;
    uint i = min(126, (uint)f);
    return lerp(wave[i].xy, wave[i + 1].xy, f - i);
}
float3 palette(float t, float3 a, float3 b, float3 c) {
    return lerp(lerp(a, b, saturate(t * 2)), c, saturate(t * 2 - 1));
}
// Rotate chroma while preserving luminance and neutrals (paper, glass, stars).
// Phase is integrated in C++, so energetic tracks travel through color faster.
float3 colorize(float3 c) {
    float y = dot(c, float3(.299, .587, .114));
    float u = dot(c, float3(-.14713, -.28886, .436));
    float v = dot(c, float3(.615, -.51499, -.10001));
    float2 chroma = rotate(float2(u, v), response.w + response.y * .22);
    chroma *= 1 + response.z * .24;
    return max(
        0, float3(y + 1.13983 * chroma.y, y - .39465 * chroma.x - .58060 * chroma.y, y + 2.03211 * chroma.x));
}
float3 finish(float3 c) {
    return pow(saturate(1 - exp(-colorize(max(0, c)))), 1 / 2.2);
}
// Direct articulation: an attack reaches its visible extreme immediately,
// followed by a short release. Slow phase motion remains secondary.
float lowDrive() {
    return saturate(levels.x * .42 + accents.x * .95);
}
float midDrive() {
    return saturate(levels.y * .40 + accents.y * .95);
}
float highDrive() {
    return saturate(levels.z * .35 + accents.z);
}
float spectrumShape(float x) {
    return saturate(band(x) * 1.5);
}
float edge(float2 uv) {
    return smoothstep(0, 0.08, min(min(uv.x, 1 - uv.x), min(uv.y, 1 - uv.y)));
}
float2 safeUnit(float2 v) {
    return v * rsqrt(max(dot(v, v), 1e-12));
}
float3 safeUnit(float3 v) {
    return v * rsqrt(max(dot(v, v), 1e-12));
}
float angleOf(float2 p) {
    return dot(p, p) > 1e-12 ? atan2(p.y, p.x) : 0;
}
float aaLine(float distance, float width) {
    return 1 - smoothstep(width, width + max(fwidth(distance), .0003), abs(distance));
}
float aaGrid(float coordinate, float width) {
    return 1 - smoothstep(width, width + max(fwidth(coordinate), .0003), abs(frac(coordinate + .5) - .5));
}
float3 theme(float t) {
    if (controls.w < .5)
        return palette(t, float3(.045, .12, .21), float3(.08, .61, .66), float3(.96, .68, .26));
    if (controls.w < 1.5)
        return palette(t, float3(.16, .035, .07), float3(.75, .18, .12), float3(1, .79, .42));
    return palette(t, float3(.045, .025, .14), float3(.39, .2, .73), float3(.48, .89, .84));
}
// Camera angles use the integrated, music-paced phases. No beat-driven camera
// shake or discontinuous changes to the field of view.
float3 orbitCamera(float3 camera, float amount) {
    camera.xz = rotate(camera.xz, amount * (.46 * sin(motion.x) + .22 * sin(phase.x)));
    camera.yz = rotate(camera.yz, amount * (.12 * sin(motion.y) + .09 * sin(phase.y)));
    return camera * (.94 - .055 * sin(motion.y));
}
float3 brightLight(float3 c) {
    float light = max(c.r, max(c.g, c.b));
    return c * saturate((light - .65) / max(.001, light));
}
// Bounded additive lens glow. The sharp HDR source is always retained; this is
// not a replacement low-resolution image or another persistent allocation.
float3 imageBloom(float2 uv) {
    // Bilinear-optimized 9x9 Gaussian: dense support avoids the duplicate
    // silhouettes produced by sparse samples around a wide circle.
    const float offset[5] = {0, 1.384615, -1.384615, 3.230769, -3.230769};
    const float weight[5] = {.227027, .316216, .316216, .070270, .070270};
    uint width, height;
    firstImage.GetDimensions(width, height);
    float2 texel = 1.0 / float2(max(1u, width), max(1u, height));
    float3 sum = 0;
    [unroll] for (uint y = 0; y < 5; y++)[unroll] for (uint x = 0; x < 5; x++) sum +=
        brightLight(firstImage.SampleLevel(linearClamp, uv + float2(offset[x], offset[y]) * texel, 0).rgb) *
        weight[x] * weight[y];
    return sum * (.45 + response.z * .35);
}
float3 studioLight(float3 n, float3 view, float3 position, float3 albedo, float gloss) {
    n = safeUnit(n);
    view = safeUnit(view);
    n *= dot(n, view) < 0 ? -1 : 1;
    float3 key = safeUnit(float3(2.4 * cos(phase.x), 1.8 + sin(phase.y) * .5, 2.8 * sin(phase.x)) - position);
    float3 fill = safeUnit(float3(-2, .4, -1.8) - position);
    float diffuse = saturate(dot(n, key)), rim = pow(1 - saturate(dot(n, view)), 3);
    float spec = pow(saturate(dot(n, safeUnit(key + view))), lerp(18, 110, gloss));
    float3 keyColor = lerp(float3(.65, .85, 1.1), theme(.85) * 1.6, .35);
    return albedo * (.09 + diffuse * 1.35 + saturate(dot(n, fill)) * .19) +
           keyColor * spec * (.12 + gloss * .9 + levels.z * .45) + theme(.25) * rim * (.22 + levels.y * .35) +
           albedo * response.y * .1;
}
float3 starField(float2 p, float density) {
    float3 result = 0;
    [unroll] for (uint i = 0; i < 2; i++) {
        float2 q = p * density * (1 + i * .73), cell = floor(q), f = frac(q) - .5;
        float rnd = hash(cell + i * 31), pixel = max(.015, length(fwidth(q)) * .6);
        float core = exp(-dot(f, f) / max(.0001, pixel * pixel));
        float halo = exp(-length(f) * 18) * .18;
        result +=
            (core + halo) * step(.986 + i * .004, rnd) * lerp(float3(.25, .45, .8), float3(1, .8, .5), rnd);
    }
    return result;
}
