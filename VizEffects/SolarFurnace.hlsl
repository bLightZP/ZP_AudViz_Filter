// @effect 1034 | Solar Furnace
// @mode feedback
// @catalog 5 1 4
// @palettes Iridescent dream | Solar amber | Violet pearl
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 480 270 40 12 0 1 33554432 1048576
// @profile 800 450 56 16 0 1 33554432 1048576
// @profile 1280 720 72 20 0 1 33554432 1048576

// Solar Furnace
// Rolling cells of flame merge above a full-width convecting plasma bed and throw sparks into a red corona.
// Advected flow field with analytic emission, hot seams and sparsely sampled embers.
// Bass expels gas from the burner, mids shear the plume sideways and high frequencies light its seams and sparks.

#include "MagicCommon.hlsli"
#include "TransientMarks.hlsli"
// An advected fold field resolves hot cores inside ascending sheets of flame.
float3 combustion(float2 uv) {
    float2 p = magicScreen(uv);
    float bass = lowDrive(), mid = midDrive(), high = highDrive();
    // An oblique cut through a continuous bed of convection cells. Adjacent
    // plumes share a glowing base and lean against one another at altitude.
    float worldX = p.x + phase.x * .35;
    float side = sin(worldX * 2.05 + phase.y * .17);
    float y = (1.15 - p.y + .12 * sin(worldX * 3.2)) / (2.18 + .39 * bass + .37 * side);
    float flow = phase.z * .84 + .74 * sin(worldX * 2.11);
    float2 q = float2(worldX * 1.38, y * 2.2 - phase.z * .84);
    float2 curl = float2(sin(2.1 * q.y + sin(q.x * 2 + phase.x)), cos(q.x * 3 - .7 * q.y));
    float gas = fbm(q * (1.8 + .35 * controls.y) + curl * .96);
    float blast = passingMark(max(0, y - .05), strikes[0], 1.42, .115);
    float shear = passingMark(y, strikes[1], 1.98, .10);
    float draft =
        worldX - .23 * sin(y * 5 - flow) * y + .29 * (gas - .44) + .26 * sin(y * 9 - flow * 2) * y * y;
    draft += signedWave(saturate(y)) * .12 * mid + .25 * shear * sin(12 * y + phase.y);
    float wick = .76 * sin(draft * 2.65);
    float profile = (.73 + .28 * blast) * pow(saturate(1 - y), .81) * smoothstep(-.15, .06, y);
    float fuel = profile - abs(wick) + (gas - .46) * (.88 + .25 * mid);
    float body = smoothstep(-.07, .12, fuel) * smoothstep(-.1, .08, y) * (1 - smoothstep(.86, 1.32, y));
    // Fold a periodic ridge through the gas field to separate white-hot seams from orange flame.
    float ridges = .5 + .5 * sin(25 * gas + 5 * worldX - 2.2 * y + curl.x * 2.8 + 2.3 * mid);
    float hot = saturate(.17 + fuel * .71 + .65 * pow(ridges, 3));
    float3 flame = lerp(float3(.33, .008, .027), float3(2.9, .36, .026), hot);
    flame = lerp(flame, float3(4.8, 2.6, .59), pow(hot, 3));
    float lip = exp(-abs(fuel) * 24) * smoothstep(.01, .25, y) * (1 - smoothstep(.76, 1.23, y));
    flame = flame * body + float3(.9, .10, .022) * lip;
    float hiss = passingMark(y, strikes[2], 1.83, .105);
    float hotSeams = pow(ridges, 5) * body;
    float whiteGas = exp(-abs(ridges - .24 - .31 * high) * 8) * body;
    flame += float3(.44, .71, 1.9) * whiteGas * (1.56 * high + .86 * hiss);
    flame += hotSeams * (float3(1.3, .55, .12) * mid + float3(.9, 1.3, 1.8) * high);
    float plasma = exp(-abs(abs(wick) - profile * .57) * 20) * (1 - smoothstep(.08, .46, y)) * body;
    flame += lerp(float3(.10, .37, 2.1), float3(.75, .04, 1.7), .5 + .5 * sin(response.w)) * plasma;
    flame += float3(1.6, .79, .12) * blast * body * (.32 + hotSeams);
    flame += float3(.31, .54, 1.37) * shear * body * pow(1 - ridges, 4);
    if (controls.w > .5)
        flame = flame.brg;
    if (controls.w > 1.5)
        flame = flame.brg;
    float3 c = flame * controls.z + float3(.13, .018, .006) * exp(-abs(wick) * 2.4 - abs(y - .2) * 2);
    float2 spark = float2(worldX * 20, p.y * 8 + phase.z * 2), delta = (frac(spark) - .5) * float2(2, .7);
    c += float3(1, .38, .055) * exp(-dot(delta, delta) * 65) * step(.94, hash(floor(spark))) *
         (.15 + high * 1.8) * smoothstep(.0, .4, y);
    float res = sin(13 * gas + worldX * 3 - y * 8 + phase.y);
    float corona = exp(-8 * abs(res)) * (1 - body) * (.24 + .25 * bass);
    c += lerp(float3(.032, .016, .20), float3(.82, .018, .081), gas) * corona;
    return c;
}
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = magicScreen(v.uv),
           vel = float2(.08 * sin(p.y * 5 + phase.z) + .07 * sin(7 * p.x - phase.y), -.26 - .19 * lowDrive());
    float2 src = v.uv - viewport.w * vel / float2(viewport.z, 1);
    // Sample the previous plume upstream so yesterday's emission rises and shears into today's flame.
    float3 old = firstImage.SampleLevel(linearClamp, saturate(src), 0).rgb;
    float keep = exp(-viewport.w * 2.1) * smoothstep(0, .025, min(src.y, 1 - src.y));
    float3 soot = combustion(v.uv);
    return float4(min(6, old * keep + soot * (1 - exp(-viewport.w * 3.4))), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float3 fresh = combustion(v.uv), smoke = firstImage.SampleLevel(linearClamp, v.uv, 0).rgb;
    float3 c = fresh + smoke * float3(.23, .12, .18);
    float peak = max(c.r, max(c.g, c.b));
    float3 embers = sqrt(max(c, 0) / (.74 + .97 * peak));
    float3 incandescent = sqrt(saturate(1 - exp(-max(0, c))));
    return float4(lerp(embers, incandescent, .58 * smoothstep(1.2, 3.3, peak)), 1);
}
