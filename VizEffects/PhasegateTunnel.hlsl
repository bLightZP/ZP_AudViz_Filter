// @effect 1013 | Phasegate Tunnel
// @mode direct
// @catalog 8 4 6
// @palettes Cobalt chase | Amber portal | Magenta flight
// @control 1 0 0 0 0.6 1.4 0.01 1 0 | Tunnel radius
// @control 2 0 0 0 -0.7 0.7 0.01 0.22 0 | Twist
// @control 3 0 0 0 0.1 1.2 0.01 0.45 0 | Travel speed
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 12 0 0 1048576 65536
// @profile 0 0 0 20 0 0 1048576 65536
// @profile 0 0 0 28 0 0 1048576 65536
// @travel tunnel

// Phasegate Tunnel
// A flight through nested glass bells, each tuned to a different region of the spectrum.
// Inverse-projected repeating gate coordinates with pixel-footprint filtering.
// Each bell answers its own bands. Bass sends a pressure front through the bells, midrange bends their waveformed mouths and treble lights crystalline beads.

#include "NativeCommon.hlsli"
#include "TransientMarks.hlsli"

// The near and far faces of each glass bell have different optical density.
// Adjacent bells own different parts of the spectrum, repeating every eight.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = (v.uv - .5) * float2(viewport.z, 1) * 2;
    p += float2(.19 * sin(motion.x * .63), .11 * cos(motion.y));
    float r = max(.018, length(p)), a = angleOf(p);
    float bass = lowDrive(), mid = midDrive(), high = highDrive();
    float u = frac(a / 6.283185 + .5), seam = sin(3.141593 * u);
    // Fade waveform displacement at the angular seam so a bell mouth closes continuously.
    float wriggle = waveform(u).x * seam * seam;
    float folds = cos(5 * a + controls.y * log(r + .1) * 4.5 + phase.x * .23);
    float aperture = 1 + .17 * folds + (.08 + .25 * mid) * wriggle;
    float depth = 2.8 * controls.x / max(.04, r * aperture);
    float z = depth + motion.z, bell = floor(z + .5), face = z - bell;
    float aa = max(.001, fwidth(z)), pitch = frac(bell * .125 + .016);
    float note = spectrumShape(pitch), gong = passingMark(max(0, log2(1 + r)), strikes[0], 1.93, .12);
    float lip = abs(face) - .035 - .035 * note;
    // Convert distance from the bell lip to pixel coverage. Distant bells gradually lose contrast instead of flickering.
    float rim = (1 - smoothstep(.0, .014 + aa, abs(lip))) / (1 + aa * 3);
    float shell = exp(-abs(face + .12) * 9) * (.24 + .76 * pow(.5 + .5 * folds, 3));
    float fringe = .5 + .5 * cos(face * 27 + a * 2 + phase.z * .34);
    float tide = .5 + .5 * sin(response.w + pitch * 6.283185);
    float3 glass = lerp(float3(.053, .053, .69), float3(.75, .014, .29), tide);
    float3 foil = lerp(float3(.04, .90, .79), float3(1.3, .79, .17), pitch);
    if (controls.w > .5) {
        glass = glass.gbr;
        foil = foil.gbr;
    }
    if (controls.w > 1.5) {
        glass = glass.gbr;
        foil = foil.gbr;
    }
    float3 c = glass * shell * (.24 + mid + note * 1.7) * (.55 + .45 * fringe);
    c += lerp(glass, foil, .64) * rim * (.50 + 1.13 * bass + 2.5 * gong + note);
    float bead = .5 + .5 * cos(14 * a + bell * .7853982 + phase.z * .46);
    c += float3(1.3, 1.0, .72) * rim * pow(bead, 12) * (.2 + high * 2.1);
    c *= smoothstep(.025, .18, r);
    return float4(sqrt(c / (.65 + max(c.r, max(c.g, c.b)))), 1);
}
