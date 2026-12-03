// @effect 1057 | Satin Cyclone
// @mode direct
// @catalog 10 1 3
// @palettes Signature material | Chromatic complement | Pearl and ink
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 0
// @profile 0 0 0 0 0 0 1048576 0
// @profile 0 0 0 0 0 0 1048576 0

// Satin Cyclone
// An asymmetric bolt of garnet satin spirals into a dark eye, with a stitched gold hem and an indigo reverse.
// Original analytic full-resolution composition with derivative-filtered contours and bounded procedural layers.
// Bass snaps a billow down the cloth, mids kink its woven ridges, and treble races along the stitched hem.

#define A_STYLE 7
#include "ExpansionACommon.hlsli"
#include "TransientMarks.hlsli"

// Bias-cut cloth twists into an off-centre eye. A single folded length of
// satin has a dark reverse, a moving anisotropic highlight and a stitched hem.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = APos(v.uv) - float2(.39 * sin(phase.x * .58), .16 * cos(phase.y * .45));
    p = rotate(p, .42);
    p.y *= 1.22;
    float r = max(.001, length(p)), a = angleOf(p), bass = lowDrive(), mid = midDrive(), high = highDrive();
    float snap = passingMark(r, strikes[0], 2.15, .21);
    float crease = passingMark(abs(r - .75), strikes[1], 1.42, .13);
    float turn = a * 3 + log(r + .12) * (3.65 + controls.y * .52) - phase.z * .81;
    turn += .38 * sin(2 * a + phase.y * .7) + .39 * bass + .9 * snap +
            ARingWave(a / A_TAU + .5) * (.19 + .46 * mid);
    // The sine identifies a fold and the cosine distinguishes its two facing directions.
    float fold = sin(turn), roll = cos(turn);
    float bend = fold * .71 + .20 * sin(3 * turn + .80 * r) + .16 * crease;
    float fall = smoothstep(-.89, -.08, roll);
    float dye = .5 + .5 * sin(response.w * .77 + r * 1.9);
    float3 silk = lerp(float3(.22, .005, .025), float3(.52, .013, .12), dye);
    float3 reverse = float3(.014, .012, .072);
    float3 warm = lerp(float3(.86, .22, .066), float3(1.05, .39, .21), dye);
    if (controls.w > .5) {
        silk = silk.brg;
        warm = warm.brg;
    }
    if (controls.w > 1.5) {
        silk = silk.brg;
        warm = warm.brg;
    }
    float grain = 137 * r + 14 * cos(turn) + phase.y;
    float weave = .5 + .5 * cos(grain) * saturate(1 - fwidth(grain) * .36);
    float3 fabric = lerp(reverse, silk, fall) * (.42 + .42 * weave + .40 * saturate(bend + .3));
    // A narrow specular lobe follows the crease; a travelling treble gleam catches the stitched edge.
    float spec = exp(-abs(bend - .43 + .23 * mid) * 6);
    fabric += warm * spec * spec * (.37 + fall * .92 + .77 * crease);
    float hem = abs(roll + .37);
    float stitch = .5 + .5 * cos(79 * r - 5 * turn);
    float gleam = passingMark(r, strikes[2], 2.97, .095);
    float goldEdge = exp(-hem * (38 - 16 * high));
    fabric += float3(1.25, .68, .24) * goldEdge * (.29 + stitch * (.37 + high * 2.4) + gleam * 2.3);
    float brushed = exp(-abs(bend + .32 + .20 * high) * 9) * (.35 + .65 * weave);
    fabric += float3(.93, .52, .40) * brushed * (.065 + 1.45 * high + .72 * gleam);
    float eye = .080 + .055 * bass;
    fabric *= smoothstep(eye - .03, eye + .09, r);
    fabric += warm * exp(-abs(r - eye) * 83) * (.17 + bass);
    return AOut(fabric);
}
