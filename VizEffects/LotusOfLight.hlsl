// @effect 1037 | Lotus of Light
// @mode direct
// @catalog 7 2 4
// @palettes Iridescent dream | Solar amber | Violet pearl
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 40 12 0 0 134217728 1048576
// @profile 0 0 56 16 0 0 134217728 1048576
// @profile 0 0 72 20 0 0 134217728 1048576

// Lotus of Light
// A tessellated pond of staggered lacquer lotuses opens at different angles, with gold pollen and jade water.
// Fold polar angle into analytic petal sectors and composite three whorls per blossom over a staggered pond.
// Bass unfurls the petals and sends out a water ring, midrange climbs their veins and treble lights their tips.

#include "MagicCommon.hlsli"
#include "TransientMarks.hlsli"

// Resolve one folded petal per whorl. The off-axis projection opens enough
// space between successive silhouettes to reveal the ribs of the layers below.
float3 whorl(float3 under, float2 p, float tier) {
    p.y += tier * .087;
    p.y *= .98 + .15 * tier;
    float count = 6 + 2 * tier;
    float angle = angleOf(p) + phase.x * (.11 - .08 * tier) + tier * .64;
    float sector = 6.283185 / count;
    // Fold polar angle into a single petal sector; the same signed outline repeats around the flower.
    float local = (frac(angle / sector + .5) - .5) * sector;
    float radius = length(p), span = (1.0 - .216 * tier) * (.85 + .31 * lowDrive());
    float2 v = radius * float2(cos(local), sin(local));
    float u = saturate((v.x - .046) / span);
    v.y += .054 * span * sin(3.141593 * u) * sin(angle - local + phase.y * .46);
    float width = .008 + span * (.23 + .09 * midDrive()) * sin(3.141593 * pow(u, .91));
    float d = max(abs(v.y) - width, max(.046 - v.x, v.x - span - .046));
    float mask = 1 - smoothstep(-.001, max(.001, fwidth(d)), d);
    float t = v.y / max(width, .012);
    float pleat = .5 + .5 * cos(12 * t + 6 * u + 2 * sin(5 * u + t));
    float ridge = exp(-abs(t) * 6);
    float pearl = .5 + .5 * cos(angle * 2.0 + phase.z * .45 + t * 1.9 + response.w);
    float3 enamel = lerp(float3(.29, .009, .06), float3(.85, .17, .32), pearl);
    enamel = lerp(enamel, float3(.34, .12, .71), tier * .16);
    float sweep = passingMark(v.x, strikes[1], 1.36, .10);
    float shadow = smoothstep(-.83, .65, t + .25 * cos(angle - local + phase.y * .33));
    float3 surface =
        enamel * (.12 + .93 * pow(saturate(1 - t * t), .6)) * (.51 + .49 * pleat) * (.42 + .65 * shadow);
    surface += float3(1.15, .56, .22) * ridge * (.25 + 1.6 * sweep);
    float gold = exp(-abs(d) * (100 - 38 * highDrive()));
    float dew = exp(-length(float2((u - .76) * 17, t * 2.5)) * 2);
    surface += float3(1.25, .56, .18) * gold * (.30 + highDrive() * 1.8);
    surface += float3(1.65, 1.24, .76) * dew * (.42 + highDrive() * 2.4);
    if (controls.w > .5)
        surface = surface.gbr;
    if (controls.w > 1.5)
        surface = surface.gbr;
    return lerp(under, surface, mask) + float3(.40, .12, .09) * gold * .12;
}
float3 blossom(float3 pond, float2 p, float seed) {
    p = rotate(p, .37 * (seed - .5)) * (.96 + .42 * seed);
    p.y = (p.y + .025) / (.71 + .12 * sin(phase.x));
    float r = length(p);
    if (r > 1.35)
        return pond;
    float3 c = pond;
    // Composite three petal rings over the water before shading the pollen at the centre.
    [unroll] for (int i = 0; i < 3; ++i) c = whorl(c, p, float(i));
    float heart = exp(-r * r * 220);
    float seeds = .5 + .5 * cos(r * (92 + controls.y * 9) - angleOf(p) * 6);
    c += float3(1.65, .78, .09) * heart * (.43 + seeds * seeds + 1.2 * lowDrive());
    return c;
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = magicScreen(v.uv) / (.75 + .25 * controls.x);
    p = rotate(p - float2(.30 * sin(phase.x), .09), .23 * sin(phase.y * .6)) * .89;
    float wavePhase = p.y * 19 + p.x * 3 + 2.95 * sin(p.x * 3.4 + phase.x) + phase.y;
    float waterLine = exp(-abs(sin(wavePhase)) * (8 + 3 * cos(p.x * 5)));
    float3 c = float3(.001, .017, .028) + float3(.012, .21, .19) * waterLine * (.40 + .9 * midDrive());
    float2 pads = p * float2(.84, 1.11) + .32;
    float2 pad = (frac(pads) - .5) * 2;
    float a = angleOf(pad), r = length(pad), lip = r - .47 - .036 * sin(6 * a);
    float cut = smoothstep(.10, .27, abs(sin(.5 * a + .21)));
    float veins = pow(.5 + .5 * cos(a * 12 + r * 3), 10);
    c = lerp(c, float3(.013, .077, .053) + veins * float3(.011, .052, .035),
             (1 - smoothstep(-.01, .01, lip)) * cut);
    c += float3(.19, .24, .055) * exp(-abs(lip) * 62) * cut * (.29 + highDrive());
    // Composite the neighbours back to front in world order. This preserves
    // every petal silhouette where large flowers overlap a planting boundary.
    float firstRow = floor(p.y / 1.29);
    [loop] for (int j = 0; j < 2; ++j) {
        float row = firstRow + j, stagger = frac(row * .5);
        float firstCol = floor(p.x / 1.76 - stagger);
        [loop] for (int k = 0; k < 2; ++k) {
            float2 root = float2((firstCol + k + stagger) * 1.76, row * 1.29);
            c = blossom(c, p - root, hash(root));
        }
    }
    float2 cell = p * 24, grit = frac(cell) - .5;
    float pollen = passingMark(frac(p.y * .48 + p.x * .17), strikes[2], 1.4, .075);
    float speck = exp(-dot(grit, grit) * 51) * step(.81, hash(floor(cell)));
    c += float3(1.23, .72, .12) * speck * (pollen * 1.8 + highDrive() * .3);
    return float4(pow(saturate(1 - exp(-max(0, c) * controls.z)), 1 / 2.2), 1);
}
