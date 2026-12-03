// @effect 1005 | Aurora Cathedral
// @mode direct
// @catalog 6 2 7
// @palettes Jade aurora | Violet dusk | Solar rose
// @control 1 0 0 0 0.4 1.6 0.01 1 0 | Curtain height
// @control 2 0 0 0 2 10 0.01 5 0 | Fold density
// @control 3 0 0 0 0.3 1.5 0.01 0.8 0 | Atmospheric depth
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 32 0 0 0 1048576 65536
// @profile 0 0 48 0 0 0 1048576 65536
// @profile 0 0 64 0 0 0 1048576 65536

// Aurora Cathedral
// Three overhead auroral curtains converge in perspective above a sharp sine-wave horizon and a rippling inlet.
// Three projected light curtains with filtered edges and rippled reflection.
// Bass sweeps the sky and leaves a wake, mids fold the curtains around the stereo waveform, and treble needles outline their hems.

#include "NativeCommon.hlsli"
#include "TransientMarks.hlsli"
// Three receding curtains above an arctic inlet. Evaluate each luminous sheet
// in projection so cost stays constant even on the 4K horizon.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = (v.uv - .5) * float2(viewport.z, -1) * 2;
    float bass = lowDrive(), mid = midDrive(), high = highDrive();
    // The signed distance to this sine-wave shore separates direct sky from reflected curtains.
    float shore = -.54 + .032 * sin(p.x * 4 + .3) + .012 * sin(p.x * 11);
    float water = 1 - smoothstep(-.004, .004, p.y - shore);
    float y = lerp(p.y, 2 * shore - p.y, water);
    float x = p.x + .065 * sin(motion.x * .32) + water * .008 * sin(p.y * 132 + phase.y * 2);
    float sweep = passingMark(abs(x + .56), strikes[0], 2.25, .24);
    float veil = passingMark(abs(x - .54), strikes[1], 1.8, .26);
    float2 stereoWave = waveform(v.uv.x);
    float3 col = lerp(float3(.003, .009, .030), float3(.023, .059, .10), exp(-abs(y + .35) * 2.6));
    col += starField(float2(x, y), 67) * (.32 + high * .6);
    float3 mint = float3(.016, .95, .46), violet = float3(.38, .075, .74);
    if (controls.w > .5) {
        mint = float3(.02, .52, 1);
        violet = float3(.19, .95, .79);
    }
    if (controls.w > 1.5) {
        mint = float3(1, .12, .30);
        violet = float3(1, .43, .07);
    }
    float dawn = .5 + .5 * cos(response.w + motion.x);
    mint = lerp(mint, mint.gbr, .39 * dawn);
    violet = lerp(violet, float3(.93, .17, .43), .54 * (1 - dawn));
    [unroll] for (int j = 0; j < 3; ++j) {
        float u = x * (1 + j * .33) + j * 2.7 + phase.y * .30;
        u += .30 * sin(x * (1.83 + j * .42) + phase.x + j * 1.16);
        float fold = sin(u * 2.3 + phase.x * .34) + .38 * cos(u * 4.7 - phase.y * .22);
        float hem = -.39 + j * .27 + (.34 + .04 * j) * fold - bass * .19 + .085 * sin(u * 8) * mid;
        hem += .20 * sin(x * 1.5 + phase.y * .7 + j * 1.3);
        hem += .16 * sweep - .10 * veil * sin(u * 3.5) + stereoWave[j % 2] * (.046 + .12 * mid);
        float h = y - hem;
        // Threads converge overhead; near and far sheets shear independently.
        u += h * (.37 + .47 * cos(x * 2.3 + j + phase.x)) + .25 * h * h * sin(x + j - phase.y);
        float filament = .5 + .5 * sin(u * (40 + controls.y * 3) + fold * 15 + 2 * sin(u * 13 + phase.z));
        float thread = filament * filament;
        float light =
            exp(-max(0, h) * (2.7 + j * .65) / max(.3, controls.x + mid * .7)) * smoothstep(-.019, .035, h);
        float3 dye = lerp(mint, violet, saturate(h * 2.3 + .21 * j));
        col += controls.z * dye * light * (.14 + thread * (.58 + mid * 1.2)) * (1 - j * .17);
        float fringe = exp(-abs(h) * 80);
        col += mint * fringe * (.18 + 1.4 * high + 1.15 * sweep);
        // Raise the thread profile to a power to concentrate treble glints along the lower curtain.
        float needle = pow(thread, 5) * light;
        col += lerp(mint, violet, .64) * needle * (.25 + 1.85 * veil + .90 * high);
    }
    float ridge = shore + .09 + .045 * sin(x * 2.6) + .016 * sin(x * 9.3);
    col =
        lerp(col, float3(.006, .018, .030), (1 - water) * (1 - smoothstep(-fwidth(y), fwidth(y), y - ridge)));
    col *= 1 - water * (.43 + .18 * sin(y * 170 + x * 3 + phase.y));
    float surface = sin(18 * y + 4 * x + phase.z + .7 * sin(x * 6 + phase.y));
    col += water * mint * exp(-abs(surface) * 21) * (.047 + .28 * mid);
    float wake = passingMark(max(0, (shore - p.y) * 2), strikes[0], .86, .034);
    col += water * mint * wake * (.19 + .17 * cos(x * 21 + p.y * 61));
    return float4(pow(1 - exp(-max(0, col)), 1 / 2.2), 1);
}
