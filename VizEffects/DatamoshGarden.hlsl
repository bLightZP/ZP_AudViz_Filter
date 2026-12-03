// @effect 1032 | Datamosh Garden
// @mode grid
// @catalog 9 8 6
// @palettes Digital jade | Coral blocks | Violet circuitry
// @control 1 0 0 0 8 48 0.01 22 0 | Block scale
// @control 2 0 0 0 0.1 1 0.01 0.65 0 | Displacement
// @control 3 0 0 0 0.15 2 0.01 0.65 0 | Recovery time
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 4 50331648 16777216
// @profile 1280 720 0 0 0 4 50331648 16777216
// @profile 1920 1080 0 0 0 4 50331648 16777216

// Datamosh Garden
// A botanical relief print in jade and copper with displaced impressions of wet ink.
// A fixed-step feedback grid accumulates displaced ink. A full-resolution pass resolves the engraved edges.
// Bass opens the fronds, mids wash across their engraved veins and high attacks separate the wet tiles from the dry print.

#include "NativeCommon.hlsli"
#include "TransientMarks.hlsli"

// A botanical relief print. Each frond owns an alternating row of leaf blades.
// A cymbal can pick up a tile of wet ink and displace that impression.
float3 garden(float2 uv) {
    float2 p = (uv - .5) * float2(viewport.z, -1) * 2;
    p = rotate(p, -.45 + .13 * sin(phase.x * .41));
    float sway = .16 * sin(p.y * 2.4 + phase.y * .43) + .06 * sin(5 * p.y - phase.x);
    float column = floor((p.x - sway) / 1.18 + .5);
    float x = p.x - sway - 1.18 * column, side = x < 0 ? -1 : 1;
    float offset = column * 1.31 + .39 * side;
    float y = p.y + .10 * sin(3.1 * p.x + phase.z * .35) + .12 * waveform(uv.y).x * midDrive();
    float u = abs(x) / (.54 + .10 * lowDrive());
    float leafPulse = passingMark(u, strikes[0], 2.15, .22);
    float arc = (.24 + .15 * lowDrive() + .12 * leafPulse) * u + .08 * sin(3.14 * u);
    float leafY = (y - arc) * 2.55 + offset;
    float row = floor(leafY + .5);
    float v = (leafY - row) / 2.55;
    float width = (.118 + .042 * midDrive()) * sin(3.141593 * saturate(u));
    float d = max(abs(v) - width, max(-u, u - 1) * .54);
    float mask = 1 - smoothstep(-.001, max(.001, fwidth(d)), d);
    float rib = v / max(.025, width);
    // A repeated vein coordinate cuts fine incisions into each printed leaf.
    float vein = abs(frac(6.8 * u - abs(rib) * .72 + .28 * sin(u * 6.2) + .5) - .5);
    float branch = exp(-abs(x) * 67);
    float period = .5 + .5 * cos(response.w + column * .87 + row * .56);
    float3 ink = lerp(float3(.009, .28, .29), float3(.047, .65, .31), period);
    float3 plate = lerp(float3(.81, .13, .061), float3(1.15, .55, .085), period);
    if (controls.w > .5) {
        ink = ink.brg;
        plate = plate.brg;
    }
    if (controls.w > 1.5) {
        ink = ink.brg;
        plate = plate.brg;
    }
    float3 paper = float3(.005, .013, .028) + plate * .022 * exp(-abs(x) * 3);
    float etch = exp(-vein * (21 + controls.x * .34));
    float flash = passingMark(abs(rib) * .58, strikes[1], 1.7, .13);
    float3 leaf = ink * (.3 + .75 * saturate(1 - abs(rib))) * (1 - .75 * etch);
    leaf +=
        plate * (.23 + .75 * flash) * etch + float3(.77, .71, .38) * exp(-abs(rib) * 15) * (.3 + highDrive());
    return lerp(paper, leaf, mask) + plate * (branch * .52 + exp(-abs(d) * 99) * (.3 + 1.4 * leafPulse));
}
float4 seed_ps(Vertex v) : SV_TARGET {
    return float4(garden(v.uv), 1);
}
float4 update_ps(Vertex v) : SV_TARGET {
    // Each tile gets a stable displacement direction. Pull ink from the previous state, then relax toward the fresh print.
    float2 tile = floor(v.uv * controls.x), direction = float2(hash(tile), hash(tile + 7)) - .5;
    float shear = accents.z * controls.y;
    float2 src = saturate(v.uv + direction * shear * timing.x * 2.2);
    float3 old = firstImage.SampleLevel(linearClamp, src, 0).rgb;
    float3 current = garden(v.uv);
    return float4(lerp(old, current, 1 - exp(-timing.x / max(.15, controls.z))), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    // Recompute the leaf print at display resolution and mix the displaced ink only onto lifted tiles.
    float3 crisp = garden(v.uv);
    float2 tile = floor(v.uv * controls.x);
    float lift = passingMark(hash(tile) * .8, strikes[2], 2.5, .15);
    float slip = (lift + .55 * accents.z) * controls.y * smoothstep(.26, .68, hash(tile + 17));
    float2 src = saturate(v.uv + float2(hash(tile + 3) - .5, hash(tile + 9) - .5) * slip * .20);
    float3 ghost = firstImage.SampleLevel(linearClamp, src, 0).rgb;
    float3 c = lerp(crisp, ghost, saturate(slip * 1.5));
    c += ghost.brg * slip * .38;
    return float4(sqrt(c / (.72 + max(c.r, max(c.g, c.b)))), 1);
}
