// @effect 1115 | Mercury Orchard
// @mode feedback
// @catalog 14 8 1
// @palettes Kiln and cobalt | Orchid glass | Lime lacquer
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Afterimage
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 50331648 16777216
// @profile 1024 576 0 0 0 1 50331648 16777216
// @profile 1600 900 0 0 0 1 50331648 16777216

// Mercury Orchard
// Pools of polished liquid metal neck together and separate inside a cobalt and tangerine light box.
// Native-resolution composition over a separately advected HDR light history.
// Bass changes meniscus depth, midrange pulls liquid bridges and treble sweeps narrow softbox reflections across the surface.

#include "OpticalHistory.hlsli"

// A compact Gaussian field provides both the meniscus and its analytic normal.
// The small independent lobes leave and rejoin the main pool during a phrase.
void bead(inout float3 field, float2 p, float2 center, float2 radii) {
    float2 inv = rcp(radii * radii), d = p - center;
    float mass = exp2(-2.35 * dot(d * d, inv));
    field += float3(mass, -3.2578 * mass * d * inv);
}
float3 mercuryField(float2 p) {
    float3 field = 0;
    float sweep = midDrive() * .16, t = phase.z * .83;
    bead(field, p, float2(-.42 + .22 * cos(t), .17 + .17 * sin(phase.y)), float2(.79, .62));
    bead(field, p, float2(.55 + .27 * sin(t * .89), -.16 + .18 * cos(t)), float2(.69, .51));
    bead(field, p, float2(-1.23 + .30 * sin(t * .93), -.30 + .22 * cos(t * 1.3)), float2(.43, .40));
    bead(field, p, float2(.91 + .31 * cos(t * .8), .56 + .15 * sin(t * 1.2)), float2(.39, .32));
    bead(field, p, float2(-.21 + .40 * cos(t * 1.35), -.66 + sweep), float2(.29, .28));
    bead(field, p, float2(.26 + .30 * sin(t * 1.52), .73 - sweep), float2(.25, .24));
    bead(field, p, float2(1.55 + .19 * sin(t), -.52 + sweep), float2(.24, .21));
    return field;
}
float3 stripRoom(float3 r, float ribs) {
    float longitude = angleOf(r.zx);
    // Read the reflected direction as a longitude on the studio light rig; fade angular detail near the pole.
    float polar = smoothstep(.035, .48, length(r.xz));
    float latitude = r.y;
    float bend = latitude + polar * (.30 * sin(longitude * 2 + phase.y * .54 + historyInfo.x) +
                                     .13 * cos(longitude * 4 + phase.z * .38));
    float key = bend - .40;
    float amber = (1 - smoothstep(.016, .22, abs(key))); // wide suspended softbox
    float opposing = filament(bend + .31, .105);
    float cut = .5 + .5 * polar * sin(longitude * 4 + phase.z * .7);
    float slats = 1 - .50 * polar * (1 - smoothstep(.2, .55, abs(sin(longitude * 11 + .35))));
    float3 c = float3(.009, .013, .032);
    float lampMix = .5 + .5 * sin(response.w * .81 + historyInfo.y * .65 + .9);
    float3 keyColor = lerp(float3(2.50, .43, .025), float3(1.85, 1.38, .11), lampMix);
    float3 blueBox = lerp(float3(.17, .026, 1.7), float3(.01, .40, 1.28), lampMix);
    c += keyColor * amber * (.32 + .74 * slats);
    c += blueBox * opposing * (.4 + 1.35 * cut);
    c += float3(.035, 1.16, .89) * filament(bend + .59, .040) * (.34 + midDrive());
    c += float3(2.7, 2.15, 1.38) * filament(key + .13, .029) * slats;
    c += float3(.76, .88, 1.6) * filament(bend + .23 + ribs * .07, .021) * (.25 + highDrive() * 1.5);
    float3 softbox = normalize(float3(-.42 + historyInfo.y * .44, .52, .84));
    float glossy = dot(softbox, r);
    c += float3(3.8, 3.55, 2.85) * smoothstep(.945, .968, glossy);
    float sweep = dot(r, normalize(float3(.70, -.21 + .21 * sin(phase.y), .65)));
    c += float3(.80, 1.10, 1.55) * smoothstep(.85, .96, sweep) * (.52 + .48 * polar);
    return c;
}
float2 framing(float2 uv) {
    float2 p = opticalPlane(uv);
    return rotate(p, .14 * sin(phase.y * .53) - .13) - float2(.10 * sin(phase.x), .05 * cos(phase.z));
}
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = framing(v.uv);
    float3 f = mercuryField(p);
    float shore = f.x - (.39 - .105 * lowDrive());
    float3 dye = lerp(float3(.03, .29, 1), float3(1.3, .18, .012), .5 + .5 * sin(p.x * 2.3 + phase.z));
    float crest = filament(shore, .033);
    float2 flow = float2(.16 * sin(3 * p.y - phase.z * .5), .22 * cos(2 * p.x + phase.y)) +
                  .21 * float2(-f.z, f.y) / (1 + length(f.yz));
    return float4(advectedLight(v.uv, flow, dye * crest, 1.25, 9.0), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = framing(v.uv);
    // The field stores height and slope together. Use the slope for highlights and height for the pool silhouette.
    float3 f = mercuryField(p);
    float shore = f.x - (.39 - .105 * lowDrive());
    float mask = smoothstep(-.002, max(.002, fwidth(shore)), shore);
    float2 slope = -f.yz * (.37 + .32 * lowDrive()) / sqrt(max(.008, shore));
    float3 normal = normalize(float3(slope, 1));
    float3 reflected = reflect(float3(0, 0, -1), normal);
    float riff = prismWave(v.uv.x) * (.26 + .42 * midDrive());
    float3 metal = stripRoom(reflected, riff);
    float fresnel = pow(1 - normal.z, 2.1);
    metal += float3(.22, .42, 1.15) * fresnel * (.19 + .32 * highDrive());
    float fringe = filament(shore, .012);
    float3 edge =
        lerp(float3(.035, .58, 1.2), float3(1.4, .80, .16), .5 + .5 * sin(4 * p.x - 3 * p.y + phase.y));
    float3 ground =
        lerp(float3(.003, .004, .019), float3(.036, .013, .093), .5 + .5 * sin(p.x * 2 - p.y * 3 + phase.x));
    float ripple = sin(45 * f.x + 4 * p.y - phase.z * 1.4);
    ground += edge * .065 * filament(ripple, .16) * smoothstep(.03, .33, f.x);
    ground += readLight(v.uv) * .53;
    return exposeGlass(lerp(ground, metal, mask) + edge * fringe * (.38 + .52 * highDrive()));
}
