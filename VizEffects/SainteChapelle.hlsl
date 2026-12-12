// @effect 1123 | Sainte Chapelle
// @mode direct
// @catalog 19 4 1
// @palettes Sapphire | Garnet | Peridot
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Rose size
// @control 2 0 0 0 0.25 2 0.01 1 0 | Glass relief
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// A luminous rose window built out of real intersecting circular tracery.
// Twelve stained lancets breathe with the low end. Each jewel takes its
// light from a band, while high transients travel across the gilt leading.
#include "PrismStudio.hlsli"

// Fold to the nearest arch. Adjacent sectors meet at identical distances.
float2 arch(float radius, float a, float count) {
    return radius * dir((frac(a * count / TAU + .5) - .5) * TAU / count);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv) / (controls.x * (.94 + .06 * cos(phase.x)));
    float r = length(p), a = angleOf(p) + .19 * sin(phase.y) + .28*phase.x;
    float beat = lowDrive(), voice = midDrive(), hats = highDrive();
    float2 q = arch(r, a, 12);
    float2 small = arch(r, a + PI/12, 12);
    float2 outer = arch(r, a, 24);
    // Each pair of offset circles defines a pointed Gothic arch.
    float lancet = length(float2(q.x - .539, abs(q.y) + .39)) - (.506 + .038 * beat);
    float cusp = length(small - float2(.726,0)) - .117;
    float ring = length(q - float2(.584,0)) - (.074 + beat * .031);
    float jewel = length(outer - float2(1.045,0)) - .112;
    float petal = length(arch(r, a + .17 * sin(phase.w), 8) - float2(.208,0)) - .086;
    float d = min(abs(lancet), min(abs(cusp),abs(ring)));
    d = min(d, min(abs(petal),abs(jewel)));
    d = min(d, min(abs(r - .32), abs(r - .875)));
    d = min(d, min(abs(r - .116),abs(r - 1.19)));
    // Repeated oculi and fan-vault ribs carry the detail into wide corners.
    float2 edgeCell = arch(r, a + PI/24, 24);
    float rib = abs(length(float2(edgeCell.x - 1.51, abs(edgeCell.y) + .26)) - .407);
    d = min(d, min(rib, abs(length(edgeCell - float2(1.46,0)) - .113)));
    // The smaller panes divide each sector into two panes of contrasting glass.
    float glassAngle = frac((a + PI / 12) * 12 / TAU);
    float panes = r * 8 + .7 * cos(12*a) + .24 * sin(24*a) * sin(r * 12);
    float wire = min(abs(frac(panes)-.5) * .095, abs(frac(2 * glassAngle)-.5) * r * .19);
    float3 azure = tint(float3(.019,.074,1.37), float3(1.45,.028,.052), float3(.04,.74,.36));
    float3 ruby = tint(float3(1.1,.012,.08), float3(.52,.024,1.3), float3(.96,.24,.013));
    float3 pigment = lerp(azure, ruby, .5 + .5 * cos(floor(panes+.5)*2.7 + floor(frac(a/TAU)*24) * 2.1 + response.w));
    pigment = lerp(pigment, float3(.012,.94,1.35), .77 * ink(lancet));
    pigment = lerp(pigment, ruby, ink(min(min(cusp,jewel), min(ring,petal))));
    float3 honey = float3(1.53,.64,.11);
    pigment = lerp(pigment, honey, ink(r - .106));
    // Cast uneven colored light through hammered glass, keeping the lead dark.
    float mottling = .42 * silk(p*17) + .32 * silk(p*49) + .26 * silk(p*117);
    float light = .12 + .89 * sq(cos(a * 3 + r * 5 - phase.z)) + 2 * spectrumShape(.5 + .5 * cos(a*5));
    light *= exp2((mottling - .55) * 4.4 * controls.y) * (.48 + voice);
    float3 col = pigment * light * (.3 + .7 * smoothstep(.001,.007,wire));
    col *= .021 + .979 * smoothstep(.009,.023,d);
    col += honey * (stroke(d - .013,.0028) + .6 * stroke(d - .023,.0016)) * (.74 + hats * 3.7);
    col += .089 * honey * filament(d - .014,.019) * (1 + 3 * passingMark(r,strikes[2],3,.07));
    col += (honey + .6) * exp(-13 * r) * (1 + beat * 3);
    return develop(col);
}
