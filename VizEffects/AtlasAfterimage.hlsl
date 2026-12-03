// @effect 1114 | Atlas Afterimage
// @mode feedback
// @catalog 13 8 2
// @palettes Kingfisher | Fire opal | Luna
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Afterimage
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 50331648 16777216
// @profile 1024 576 0 0 0 1 50331648 16777216
// @profile 1600 900 0 0 0 1 50331648 16777216

// Atlas Afterimage
// A live silk moth spreads its engraved wings across a faceted cabinet of rotating optical afterimages.
// Native-resolution composition over a separately advected HDR light history.
// Bass opens the wings, midrange sweeps iridescence along the veins and treble lights the eyespots.

#include "OpticalHistory.hlsli"

float2 mothPlane(float2 uv) {
    float2 p = opticalPlane(uv);
    p -= float2(.32 * sin(phase.x * .57), .20 * cos(phase.y * .62));
    p = rotate(p, .14 * sin(phase.y * .71) + .06 * sin(phase.z * .42) + .13 * historyInfo.y);
    p.x = abs(p.x) / (.86 + .12 * sin(phase.w * .94) + .22 * lowDrive());
    return p;
}

// Use span and signed cross-wing distance as material coordinates. This holds
// every scale and vein to its own lobe when the projection changes on a kick.
float3 lobe(float2 p, bool fore, out float mask) {
    float span = fore ? 1.55 : 1.17;
    float u = saturate(p.x / span);
    float arch = sin(3.141593 * u);
    float flap = .15 * sin(phase.w * 1.23) + .15 * lowDrive();
    float axis = fore ? .015 + (.51 + flap) * u + .16 * arch : -.02 - (.55 - flap * .55) * u - .046 * arch;
    float scallop = fore ? .025 : .07;
    float halfWidth = (fore ? .32 : .38) * pow(max(0, arch), .73);
    halfWidth *= 1 + scallop * sin(u * 32 + 1.3);
    // Long pointed swallowtail, with a narrow luminous trailing edge.
    if (!fore)
        axis -= .28 * exp(-48 * (u - .79) * (u - .79));
    float y = p.y - axis;
    float d = max(abs(y) - halfWidth, max(-p.x, p.x - span));
    mask = 1 - smoothstep(-.002, max(.002, fwidth(d)), d);
    float v = y / max(.028, halfWidth);
    float vibration = prismWave(u) * (.08 + .24 * midDrive());
    float fiber = u * 8.2 + v * .83 + .48 * sin(3.6 * v + u * 4 + phase.z * .23) + vibration;
    float vein = abs(frac(fiber) - .5);
    float hue = .5 + .5 * sin(u * 9.7 + v * 2.6 + phase.z * .69 + 1.45 * midDrive());
    float iridescence = smoothstep(.15, .87, .5 + .5 * sin(response.w * 1.43 + historyInfo.y * 1.2));
    float3 coolTip = lerp(float3(.012, .91, .49), float3(.14, .13, 1.42), iridescence);
    float3 hotTip = lerp(float3(1.82, .53, .036), float3(1.36, .016, .53), iridescence);
    float3 cold = lerp(float3(.046, .007, .24), coolTip, hue);
    float3 warm = lerp(float3(.23, .006, .20), hotTip, .5 + .5 * sin(4 * v + u * 7 - phase.y * .4));
    float swath = smoothstep(.25, .73, .5 + .5 * sin(u * 6 + v * 2.2 + phase.y * .41 + historyInfo.x * 1.1));
    float3 silk = lerp(cold, warm, swath);
    float tilt = .5 + .5 * cos(v * 2 + u * 4 - phase.w * .25);
    float rib = filament(vein, .075);
    float cellEdge = abs(sin((v + .26 * sin(u * 9 + v * 2)) * 13 + u * 9));
    float scaleFrequency = 188 * p.x + 14 * v + 5 * sin(v * 10);
    float scales = .5 + .5 * cos(scaleFrequency) * saturate(1 - fwidth(scaleFrequency) * .32);
    float3 skin = silk * (.14 + .95 * tilt) * (.38 + .62 * scales) * (1 - .86 * rib);
    skin += float3(.95, .48, .15) * filament(vein, .019) * (.3 + .6 * midDrive());
    skin += lerp(silk, float3(.95, .65, .39), .33) * filament(cellEdge, .085) * (.23 + 1.6 * highDrive());
    float2 oc = float2((u - (fore ? .72 : .52)) * 5.4, (v - (fore ? .05 : -.22)) * 1.85);
    // Shade an eyespot in local wing coordinates so it stays attached as the forewing opens.
    float eye = length(float2(oc.x + oc.y * .18, oc.y));
    skin *= lerp(.055, 1, smoothstep(.47, .93, eye));
    skin += float3(.20, 1.45, 1.3) * filament(eye - .65, .060) * (.38 + highDrive());
    skin += float3(1.6, .62, .09) * filament(eye - .97, .055);
    skin += float3(.67, .99, 1) * filament(length(oc - float2(-.13, .13)), .105);
    float3 edgeColor = lerp(float3(.04, .54, .92), float3(1.3, .42, .08), swath);
    return skin * mask + edgeColor * filament(d, .0045) * (.45 + midDrive());
}
float3 body(float2 p) {
    float thorax = length((p - float2(0, .014)) * float2(22, 4.5));
    float abdomen = length((p + float2(0, .15)) * float2(33, 4.8));
    float casing = min(thorax, abdomen);
    float segments = .5 + .5 * cos(p.y * 94);
    float3 c = float3(.67, .37, .09) * filament(casing - .92, .13) * (.35 + .65 * segments);
    c += float3(.13, .23, .24) * exp(-1.8 * casing);
    float face = length((p - float2(0, .16)) * float2(32, 27));
    c += float3(.97, .67, .30) * filament(face - .88, .18);
    float a = saturate((p.y - .15) / .32);
    float antenna = abs(p.x - (.015 + .19 * a * a));
    return c + float3(.85, .64, .26) * filament(antenna, .003) * smoothstep(.15, .18, p.y) *
                   (1 - smoothstep(.44, .48, p.y));
}
float3 sparkDust(float2 p) {
    float2 q = p * 17 + float2(.7 * sin(phase.y), phase.z * .41), cell = floor(q), f = frac(q) - .5;
    float r = hash(cell);
    float2 offset = .55 * float2(r - .5, hash(cell + 3) - .5);
    float spark = filament(length(f - offset), .035) * smoothstep(.90, .99, r);
    return lerp(float3(.18, .32, .58), float3(1.55, .53, .07), r) * spark * (.29 + highDrive());
}
// Carry the previous wings through a slowly turning optical field and inject fresh luminous detail.
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = opticalPlane(v.uv), m = mothPlane(v.uv);
    float2 spiral = float2(-p.y, p.x);
    float2 flow = p * (.24 + .32 * lowDrive()) + spiral * (.34 * sin(p.x * 2 + phase.y * .65)) +
                  float2(.17 * sin(4 * p.y + phase.z), .21 * cos(p.x * 3 - phase.y));
    float foreMask, hindMask;
    float3 ink = lobe(m, true, foreMask) + lobe(m, false, hindMask);
    return float4(advectedLight(v.uv, flow, ink, 1.42, 7), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = opticalPlane(v.uv), m = mothPlane(v.uv);
    float3 echo = readLight(v.uv);
    float foreMask, hindMask;
    float3 hind = lobe(m, false, hindMask);
    float3 fore = lobe(m, true, foreMask);
    float3 live = hind * (1 - foreMask * .9) + fore;
    float halo = .035 / (.4 + dot(p, p));
    float3 c = float3(.001, .003, .013) + float3(.05, .27, .42) * halo + sparkDust(p);
    // Reflected specimens cross the four sides of the cabinet. Only their
    // accumulated impressions enter these facets, leaving the live moth sharp.
    float2 pane = rotate(p, .53 + .15 * sin(phase.y * .41));
    pane += float2(.20 * phase.x, .10 * sin(phase.z));
    float2 tile = pane * float2(.66, .84);
    float2 facet = abs(frac(tile) * 2 - 1);
    float2 replica = float2(.06 + .88 * facet.x, .09 + .81 * facet.y);
    float3 impression = readLight(replica);
    float lead = min(abs(frac(tile.x + .5) - .5), abs(frac(tile.y + .5) - .5));
    float flange = filament(lead, .006);
    float glass = .5 + .5 * sin(pane.x * 4 + pane.y * 2 + response.w);
    float3 surround = (impression / (1 + .80 * impression)) * (.42 + .46 * glass) +
                      float3(.065, .30, .24) * flange * (.45 + highDrive());
    c += surround * (1 - max(foreMask, hindMask)) + echo * lerp(.42, .045, max(foreMask, hindMask)) +
         live * (1.0 + .21 * response.y);
    float thorax = length((m - float2(0, .015)) * float2(23, 4.7));
    float abdomen = length((m + float2(0, .15)) * float2(34, 5.1));
    c *= lerp(.08, 1, smoothstep(.85, 1.12, min(thorax, abdomen)));
    c += body(m);
    return exposeGlass(c);
}
