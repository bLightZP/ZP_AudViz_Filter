// @effect 1033 | Mycelium Dream
// @mode direct
// @catalog 4 1 4
// @palettes Iridescent dream | Solar amber | Violet pearl
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 40 12 0 0 134217728 1048576
// @profile 0 0 56 16 0 0 134217728 1048576
// @profile 0 0 72 20 0 0 134217728 1048576

// Mycelium Dream
// Three luminous caps rise above an interwoven mycelial network carrying pulses between the stems.
// Three depth-ordered analytic cap and stem surfaces with projected gills.
// Bass swells the caps and sends sap up the stems, mids excite the gills and treble catches pores and spores.

#include "MagicCommon.hlsli"
#include "TransientMarks.hlsli"
// Layered low-angle caps. The upper dome and the underside meet at the same rim.
float3 cap(float3 scene, float2 p, float seed) {
    float bass = lowDrive(), mid = midDrive(), high = highDrive();
    p.x -= .065 * sin(phase.x * .45 + seed) * (1 - p.y);
    float swell = passingMark(abs(p.x), strikes[0], 1.65, .16);
    float x = p.x / (.77 + .31 * bass), crown = sqrt(saturate(1 - x * x));
    float tilt = .11 * sin(seed * 2.4 + phase.x * .46);
    float lip = .14 * x * x + tilt * x + .025 * sin(x * 9 + seed) - .080 * swell - .07 * bass;
    float underside = .27 + .09 * sin(seed + phase.y * .37);
    float top = lip - crown * (.52 + .14 * mid), bottom = lip + crown * underside;
    float aa = max(fwidth(p.y) + fwidth(x), .0005);
    float stemWidth = .07 + .075 * saturate(p.y) + .05 * exp(-abs(p.y - .25) * 5);
    float stemX = p.x - .10 * sin(3 * p.y + seed) * p.y;
    // Mask the tapered stem before painting the dome, so its sap channels disappear behind the cap.
    float stem = 1 - smoothstep(-aa, aa, abs(stemX) - stemWidth);
    float3 flesh =
        lerp(float3(.035, .018, .11), float3(.68, .35, .62), saturate(.55 - .47 * stemX / stemWidth));
    flesh *= .80 + .20 * cos(stemX * 110 + sin(p.y * 6 + seed) * 3);
    float sap = passingMark(saturate(1 - p.y), strikes[0], 2.2, .13);
    float vessels = .5 + .5 * cos(stemX * 147 + 3.3 * sin(p.y * 6.3 + seed));
    flesh += float3(.05, 1.45, .71) * sap * pow(vessels, 4);
    scene = lerp(scene, flesh, stem * smoothstep(.01, .1, p.y));
    float mask = 1 - smoothstep(-aa, aa, max(abs(x) - 1, max(top - p.y, p.y - bottom)));
    float h = saturate((lip - p.y) / max(.015, lip - top));
    float3 n = normalize(float3(x, h * 1.5, max(.001, sqrt(saturate(1 - x * x - h * h)))));
    float latitude = h * 8 + x * 1.6 + .8 * sin(x * 8 + seed + phase.y * .35);
    float3 skin = lerp(float3(.16, .008, .15), float3(.68, .035, .21), n.z);
    float marble = .5 + .5 * sin(14 * h + 3 * sin(6.4 * x + phase.y * .43) + 3 * x + seed);
    skin *= .30 + .65 * marble + .28 * n.z;
    skin += lerp(float3(.022, .23, .33), float3(.72, .085, .018), marble) * pow(saturate(1 - n.z), 3);
    skin += float3(.85, .20, .045) * exp(-abs(frac(latitude) - .5) * 19) * (.4 + mid);
    skin += float3(1, .67, .32) * pow(saturate(dot(n, normalize(float3(-.43, .69, .7)))), 26);
    float2 atlas = float2(atan2(n.x, .12 + n.z) * 4, h * 6);
    float pore = 1 - smoothstep(.07, .14, length(frac(atlas) - .5 + (.5 - hash(floor(atlas))) * .2));
    float spores = passingMark(abs(x), strikes[2], 2.65, .16);
    float lacquer = .5 + .5 * sin(response.w + seed * .62);
    skin *= lerp(float3(.83, .35, 1.4), float3(1.2, .76, .42), lacquer);
    skin += float3(1.6, 1.05, .39) * pore * (.26 + high * 1.9 + spores * 2);
    float gy = (p.y - lip) / underside, angle = atan2(x, gy + .015);
    // Use angle about the cap centre to fan the gills. A passing midrange hit lights each rib in succession.
    float folds =
        .5 + .5 * cos(angle * (37 + floor(controls.y) * 4) + 3 * length(float2(x, gy)) - phase.y * .4);
    float gillDepth = saturate(gy / max(crown, .03));
    float3 gills =
        lerp(float3(.012, .004, .055), float3(.024, .78, .53), pow(folds, 4)) * (.12 + .85 * gillDepth + mid);
    float vein = passingMark(abs(x) * .75 + gillDepth * .3, strikes[1], 1.8, .11);
    gills += lerp(float3(.27, .26, 1.25), float3(1.6, .32, .055), lacquer) * pow(folds, 8) *
             (.19 + .85 * high + vein * 3.4 + swell * 1.7) * (.4 + gillDepth);
    skin += float3(.95, .28, .10) * exp(-abs(frac(latitude) - .5) * 15) * high;

    float3 material = lerp(skin, gills + float3(.23, .08, .25) * crown, smoothstep(-aa, aa, p.y - lip));
    material += float3(.55, 1, .76) * exp(-abs(p.y - lip) * 85) * crown * (.5 + high * 1.5);
    if (controls.w > .5)
        material = material.gbr;
    if (controls.w > 1.5)
        material = lerp(material, float3(.37, .6, 1) * dot(material, float3(.3, .6, .1)), .65);
    return lerp(scene, material * controls.z, mask);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = magicScreen(v.uv);
    float3 c = float3(.007, .028, .044) * (.35 + noise(p * 3 + motion.xy * .05)) +
               float3(.015, .09, .082) * exp(-abs(p.y - .32) * 2);
    // Distant trunks and luminous spores create depth behind the nearer caps.
    float2 forest = float2(p.x * 5.3 + .06 * sin(p.y * 3), p.y);
    float trunk = abs(frac(forest.x) - .5);
    c *= 1 - .38 * exp(-trunk * (7 + hash(floor(forest.x)) * 15));
    c += float3(.025, .10, .077) * exp(-abs(p.x + .72 + p.y * .38) * 1.8);
    float shaft = .5 + .5 * cos(4 * p.x + 1.45 * p.y + phase.x * .25);
    c *= .35 + .55 * shaft;
    c += float3(.09, .14, .071) * pow(shaft, 9) * (1 - smoothstep(-.76, .96, p.y)) * .48;
    // Branching fibres in the understorey carry a separate sweep between
    // foreground stems. The two oblique lattices have different parallax.
    float2 net = p + float2(phase.x * .13, 0);
    float front = passingMark(frac(net.x * .30 + net.y * .28), strikes[0], 1.45, .10);
    [unroll] for (int layer = 0; layer < 2; ++layer) {
        float2 root = rotate(net, layer == 0 ? .36 : -.57) * (3.1 + layer * 2.2);
        root.x += .62 * sin(root.y * 1.34 + phase.x + layer) + .18 * sin(root.y * 3.8 + phase.z * .31);
        float ridge = abs(frac(root.x) - .5);
        float branch = abs(frac(root.x + .44 * abs(sin(root.y * 2.15))) - .5);
        float fil = exp(-ridge * 27) + .39 * exp(-branch * 46);
        float sap = .5 + .5 * cos(root.y * 3.2 - phase.z + root.x);
        c += lerp(float3(.006, .25, .21), float3(.36, .045, .24), sap) * fil *
             (.56 + 1.8 * front + .31 * midDrive()) / (1 + layer);
    }
    float parallax = .23 * sin(phase.y * .50), bank = .14 * sin(phase.z * .29);
    c = cap(c, rotate(p - float2(.63 + parallax * .25, -.28), .13) / .54, 2) * .87;
    c = cap(c, rotate(p - float2(1.17 + parallax, .28), -.30 + bank) / .81, 4);
    c = cap(c, rotate(p - float2(-.51 + parallax * 1.5, -.33), .18 + bank) / 1.32, 1);
    float2 dust = p * 11 + float2(.25 * sin(motion.x), phase.y * .35), offset = frac(dust) - .5;
    float spores = passingMark(saturate(.55 - p.y) + .15 * abs(p.x), strikes[2], 1.15, .14);
    float motes = exp(-dot(offset, offset) * 82) * step(.82, hash(floor(dust)));
    c += float3(.42, .93, .67) * motes * (.14 + highDrive() * 1.4 + 4 * spores);
    return float4(pow(1 - exp(-max(0, c) * 1.6), 1 / 2.2), 1);
}
