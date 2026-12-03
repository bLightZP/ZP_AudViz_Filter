// @effect 1116 | Voltage Arcade
// @mode feedback
// @catalog 15 8 1
// @palettes Electric amber | Pink ion | Green phosphor
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Afterimage
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 50331648 16777216
// @profile 1024 576 0 0 0 1 50331648 16777216
// @profile 1600 900 0 0 0 1 50331648 16777216

// Voltage Arcade
// A banking flight through an angular vault of suspended signal rails, luminous portals and clusters of racing lights.
// Native-resolution composition over a separately advected HDR light history.
// Bass expands and ignites the ribs, midrange opens the lit regions of the walls and treble sends packets of light along the rails.

#include "OpticalHistory.hlsli"

void signage(out float3 hot, out float3 cool) {
    float cue = smoothstep(.12, .88, .5 + .5 * sin(response.w * 1.36 + historyInfo.y * .96));
    hot = lerp(float3(2.4, .09, .015), float3(1.46, .013, .54), cue);
    cool = lerp(float3(.016, .76, .51), float3(.41, 1.18, .01), cue);
}
struct Corridor {
    float z;
    float side;
    float lane;
    float2 ray;
    float2 eye;
};
Corridor projectVault(float2 uv) {
    float2 p = opticalPlane(uv);
    float2 vanishing = float2(.39 * sin(phase.y * .82), .22 * cos(phase.z * .39));
    p = rotate(p - vanishing, .24 + .31 * sin(phase.z * .58));
    // Intersect eight clipped planes of an asymmetric octagonal vault.
    float2 origin = float2(.16 * sin(phase.z * .84), .10 * cos(phase.z));
    float2 cardinal = sign(p);
    float2 diagonal = cardinal * .70710678;
    float2 choice = p * cardinal / (1 - cardinal * origin);
    float2 normal = choice.x > choice.y ? float2(cardinal.x, 0) : float2(0, cardinal.y);
    float invZ = max(choice.x, choice.y);
    float bevel = dot(diagonal, p) / (.96 - dot(diagonal, origin));
    if (bevel > invZ) {
        normal = diagonal;
        invZ = bevel;
    }
    Corridor c;
    c.z = min(110, 1 / max(.009, invZ));
    float2 hit = origin + c.z * p;
    c.side = dot(hit, float2(-normal.y, normal.x));
    c.lane = dot(normal, float2(2, 3));
    c.ray = p;
    c.eye = origin;
    return c;
}
float latticeDistance(float x) {
    return abs(frac(x + .5) - .5);
}
float traceLine(float x, float w) {
    float footprint = max(fwidth(x), .0001), d = latticeDistance(x);
    return (1 - smoothstep(w, w + footprint * .80, d)) * (1 - smoothstep(.30, .92, footprint));
}
float3 vaultLights(Corridor c) {
    float travel = phase.w * 1.9;
    // Repeated depth intervals form ribs. Moving packets follow their longitudinal rails.
    float along = c.z * 1.52 + travel;
    float bay = floor(along);
    float lane = c.side;
    float warm = .5 + .5 * sin(bay * 1.71 + c.lane * 1.9 + phase.y * .48);
    float3 hot, cool;
    signage(hot, cool);
    float3 color = lerp(cool, hot, smoothstep(.25, .72, warm + historyInfo.y * .15));
    float span = saturate(1 - abs(lane) * 1.23);
    float frame = traceLine(along, .019 + .033 * lowDrive());
    float spine = traceLine((lane + .018 * sin(c.z * .8 - phase.z)) * 3, .022);
    float running = frac(along - .31 * c.lane - .36 * phase.w);
    float parcel = exp(-running * (10 - 3 * midDrive()));
    float3 light = color * (frame * (.37 + 1.9 * lowDrive()) + spine * (.12 + parcel * (1.5 + highDrive())));
    float panels = along * .5 + c.lane * .26, aperture = latticeDistance(panels);
    float border = .25 + .13 * midDrive(), plate = 1 - smoothstep(border, border + .035, aperture);
    float gills = traceLine(lane * 10 + .35 * sin(along * 2.2) + .23 * c.lane, .078);
    light += color * plate * gills * (.13 + .64 * midDrive()) * (.20 + span);
    float flash = filament(running - .19, .05 + .028 * highDrive());
    float lamp = traceLine(lane * 5 + .25, .055);
    light += float3(1.6, 1.14, .61) * lamp * flash * (.4 + highDrive() * 2.2);
    // A live oscilloscope crosses each panel on its own rail.
    float scope = prismWave(c.z * .085 + phase.x * .1);
    float wire = abs(lane - .14 * sin(c.z * .68 + .62 * c.lane) - scope * (.20 + .25 * midDrive()));
    light += float3(.20, 1.05, .81) * filament(wire, .009) * (.34 + .8 * midDrive());
    float fog = exp(-c.z * .077);
    return light * fog;
}
// Two nearby moving planes can occlude the wall and its echo. Their staggered
// blades let the changing aperture read in silhouette even on a bright chord.
float3 shutters(Corridor c, float3 behind) {
    float passage = phase.w * .42;
    float3 hot, cool;
    signage(hot, cool);
    [unroll] for (int i = 1; i >= 0; --i) {
        float z = (i + 1 - frac(passage)) * 3.8;
        float serial = floor(passage) + i;
        float2 plate = rotate(c.eye + c.ray * z, serial * 1.964 + .35 * historyInfo.y);
        float2 a = float2(abs(plate.x + .19 * plate.y), plate.y * sign(plate.x + .001));
        float groove = sin(serial * 1.73);
        float gap = .46 + .23 * lowDrive() + .12 * groove;
        float cut = a.x - gap - .24 * a.y;
        float outline = max(-cut, max(abs(a.y + .08) - .69, a.x - .96));
        float coverage = (1 - smoothstep(-.002, max(.002, fwidth(outline)), outline)) *
                         smoothstep(.0, .05, c.z - z) * (1 - smoothstep(5.8, 7.55, z));
        float ribs = traceLine(a.y * 15 + a.x * 4, .034);
        float3 enamel = float3(.006, .012, .025) + float3(.052, .076, .074) * ribs;
        float rim = filament(cut, .0125) + .27 * filament(cut, .043);
        float3 lamp = lerp(hot, cool, .5 + .5 * groove);
        float chevrons = traceLine((a.x - .32 * abs(frac(a.y * 3.5) - .5)) * 9, .12);
        float glyph = smoothstep(.05, .08, cut) * (1 - smoothstep(.19, .22, cut)) * chevrons;
        enamel += lamp * (rim * (.65 + lowDrive()) + glyph * (.29 + .85 * highDrive()));
        behind = lerp(behind, enamel, coverage);
    }
    return behind;
}
float4 update_ps(Vertex v) : SV_TARGET {
    Corridor c = projectVault(v.uv);
    float2 flow = c.ray * (.41 + .53 * lowDrive()) + float2(-c.ray.y, c.ray.x) * (.12 + .15 * sin(phase.z));
    return float4(advectedLight(v.uv, flow, vaultLights(c), 2.55, 8.5), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    Corridor c = projectVault(v.uv);
    float r = length(c.ray);
    // Apply depth fog to the vault and use previous-frame light for the afterglow around the portals.
    float depthFog = (1 - exp(-c.z * .13));
    float hot = filament(r, .054);
    float3 air = float3(.004, .007, .020) + depthFog * float3(.09, .035, .047);
    air += float3(1.5, .45, .085) * hot * (.68 + lowDrive());
    float3 echo = readLight(v.uv);
    return exposeGlass(shutters(c, air + vaultLights(c) + echo * (.30 + .09 * response.z)));
}
