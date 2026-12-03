// @effect 1113 | Op Art Oasis
// @mode direct
// @catalog 12 8 3
// @palettes Prismatic mineral | Amber and verdigris | Violet and cyan
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 3840 2160 0 0 0 0 1048576 0
// @profile 3840 2160 0 0 0 0 1048576 0
// @profile 3840 2160 0 0 0 0 1048576 0

// Op Art Oasis
// Three rolling optical lenses distort a black-and-ivory print with displaced spot inks.
// Original full-resolution analytic 2.5D shader; derivative coverage, bounded loops, finite analytic glow and soft-knee colour mapping. No intermediate-resolution scene buffer.
// Bass flexes the lenses, mids hinge the stripes around the waveform and treble separates the cyan and red ink plates.

#define B_THEME 6
#include "ExpansionBCommon.hlsli"
#include "TransientMarks.hlsli"
// Monochrome optical sculpture: refractive convex lenses bend striped paper into three-dimensional relief.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = bScreen(v.uv), q = rotate(p, sin(motion.x) * .08);
    float3 col = 0;
    float lens = 0, shine = 0, shadow = 1;
    [unroll] for (int k = 0; k < 3; ++k) {
        // For each lens, estimate the height of a sphere and use its projected slope to refract the print.
        float2 centre = float2((k - 1) * .92, .22 * sin(phase.x * .2 + k * 2)), d = q - centre;
        float bounce = passingMark(abs(p.x - (k - 1) * .92), strikes[0], 2.45, .17);
        d.y -= .15 * bounce * (k == 1 ? -1 : 1);
        float radius = .40 + lowDrive() * .22, r = length(d), mask = bFill(r - radius);
        float z = sqrt(saturate(1 - dot(d, d) / (radius * radius)));
        float2 skew = float2(d.y, -d.x) * (.18 + .55 * midDrive());
        q += (d * .95 + skew) * z * z * mask;
        lens += z * mask;
        float3 n = float3(d / radius, z);
        shine += pow(saturate(dot(n, safeUnit(float3(-.3, .5, 1)))), 70) * mask;
        shadow *= 1 - .28 * bFill(length(d - float2(.035, -.03)) - radius);
    }
    float bend = sin(q.x * 2 - phase.y) * .08 + bWave(v.uv.x) * (.055 + .15 * midDrive());
    float hinge = passingMark(abs(p.y + .04), strikes[1], 1.85, .13);
    bend += .13 * hinge * sin(q.x * 4.7 - phase.y);
    float stripe = (q.y + bend) * (18 + controls.y * 2), s = sin(stripe * BPI + phase.z * .1),
          aa = max(fwidth(s), .002);
    float ink = smoothstep(-aa, aa, s), shade = (.55 + lens * .35) * shadow;
    col = lerp(float3(.003, .005, .008), float3(.78, .79, .72), ink) * shade;
    col += float3(1, 1, 1) * shine * (.6 + highDrive());
    col += bHue(.2) * bGlow(s, .018) * midDrive() * .15;
    float fringe = exp(-abs(s) * 7) * saturate(lens) * (.23 + .8 * highDrive());
    col +=
        lerp(float3(.02, .54, .73), float3(.92, .12, .055), .5 + .5 * sin(q.x * 3 + phase.y * .3)) * fringe;
    // Shift the two ink masks in opposite directions while retaining the common black registration.
    // Two spot inks briefly separate from the black plate after a high attack.
    float slip = passingMark(abs(q.x + .25), strikes[2], 2.65, .19);
    float registerShift = (.012 + .86 * highDrive() + slip * .63) * saturate(lens + .41);
    float redInk = smoothstep(-aa, aa, sin(stripe * BPI + phase.z * .1 + registerShift));
    float cyanInk = smoothstep(-aa, aa, sin(stripe * BPI + phase.z * .1 - registerShift));
    col *= 1 - float3(.13, .81, .73) * saturate(ink - redInk);
    col += float3(.025, .56, .72) * saturate(cyanInk - ink);
    return bFinish(col);
}
