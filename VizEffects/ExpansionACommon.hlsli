#include "NativeCommon.hlsli"
// Original analytic optics for the expansion. All contours are resolved at the
// output pixel footprint; no history buffer, low-resolution upsample or assets.
static const float A_PI = 3.14159265;
static const float A_TAU = 6.28318531;
float2 APos(float2 uv) {
    return (uv - .5) * float2(viewport.z, -1) * 2 / (.72 + .28 * controls.x);
}
float AWave(float u) {
    return dot(waveform(saturate(u)), float2(.5, .5));
}
// A causal waveform window is not periodic. Taper its circular join so the
// first and last unrelated samples cannot tear an otherwise closed contour.
float ARingWave(float u) {
    float seam = sin(A_PI * frac(u));
    return AWave(frac(u)) * seam * seam;
}
// Each composition selects an authored material harmony. Motion explores that
// harmony; global hue rotation must not turn every material into the same mud.
#ifndef A_STYLE
#define A_STYLE 0
#endif
float3 AHue(float u) {
#if A_STYLE == 0
    const float3 dark = float3(.025, .09, .25), mid = float3(.28, .67, .78), light = float3(1, .72, .78);
#elif A_STYLE == 1
    const float3 dark = float3(.065, .015, .16), mid = float3(.30, .055, .48), light = float3(1, .42, .10);
#elif A_STYLE == 2
    const float3 dark = float3(.006, .045, .12), mid = float3(.015, .48, .56), light = float3(.95, .43, .15);
#elif A_STYLE == 3
    const float3 dark = float3(.08, .006, .035), mid = float3(.65, .035, .07), light = float3(1, .55, .12);
#elif A_STYLE == 4
    const float3 dark = float3(.035, .09, .13), mid = float3(.20, .52, .53), light = float3(.94, .86, .73);
#elif A_STYLE == 5
    const float3 dark = float3(.008, .06, .085), mid = float3(.015, .52, .55), light = float3(.94, .63, .19);
#elif A_STYLE == 6
    const float3 dark = float3(.12, .012, .005), mid = float3(.78, .12, .025), light = float3(1, .73, .26);
#elif A_STYLE == 7
    const float3 dark = float3(.015, .045, .18), mid = float3(.10, .28, .78), light = float3(.62, .80, 1);
#elif A_STYLE == 8
    const float3 dark = float3(.02, .055, .15), mid = float3(.035, .47, .60), light = float3(1, .65, .20);
#elif A_STYLE == 9
    const float3 dark = float3(.08, .015, .20), mid = float3(.52, .04, .50), light = float3(.20, .70, 1);
#elif A_STYLE == 10
    const float3 dark = float3(.015, .08, .16), mid = float3(.03, .70, .80), light = float3(1, .34, .08);
#elif A_STYLE == 11
    const float3 dark = float3(.12, .008, .002), mid = float3(.92, .16, .006), light = float3(1, .82, .28);
#elif A_STYLE == 12
    const float3 dark = float3(.02, .025, .18), mid = float3(.04, .38, .90), light = float3(.98, .14, .44);
#elif A_STYLE == 13
    const float3 dark = float3(.08, .012, .01), mid = float3(.85, .28, .05), light = float3(1, .86, .59);
#elif A_STYLE == 14
    const float3 dark = float3(.045, .025, .10), mid = float3(.42, .18, .30), light = float3(.97, .65, .26);
#elif A_STYLE == 15
    const float3 dark = float3(.01, .055, .075), mid = float3(.025, .49, .42), light = float3(.59, 1, .76);
#elif A_STYLE == 16
    const float3 dark = float3(.055, .025, .11), mid = float3(.48, .26, .16), light = float3(.96, .73, .46);
#elif A_STYLE == 17
    const float3 dark = float3(.015, .07, .10), mid = float3(.04, .48, .47), light = float3(1, .35, .28);
#elif A_STYLE == 18
    const float3 dark = float3(.01, .035, .13), mid = float3(.035, .38, .66), light = float3(.56, .95, .96);
#elif A_STYLE == 19
    const float3 dark = float3(.105, .009, .055), mid = float3(.72, .045, .35), light = float3(1, .48, .23);
#elif A_STYLE == 20
    const float3 dark = float3(.025, .07, .10), mid = float3(.16, .52, .62), light = float3(1, .77, .37);
#elif A_STYLE == 21
    const float3 dark = float3(.012, .05, .08), mid = float3(.03, .42, .27), light = float3(.93, .75, .27);
#elif A_STYLE == 22
    const float3 dark = float3(.04, .025, .13), mid = float3(.07, .51, .72), light = float3(.94, .30, .57);
#elif A_STYLE == 23
    const float3 dark = float3(.05, .008, .13), mid = float3(.36, .035, .66), light = float3(1, .43, .12);
#elif A_STYLE == 24
    const float3 dark = float3(.015, .035, .09), mid = float3(.04, .57, .65), light = float3(.97, .27, .46);
#elif A_STYLE == 25
    const float3 dark = float3(.004, .025, .08), mid = float3(.01, .24, .48), light = float3(.12, .91, .95);
#elif A_STYLE == 26
    const float3 dark = float3(.035, .015, .10), mid = float3(.03, .57, .75), light = float3(.96, .075, .20);
#elif A_STYLE == 27
    const float3 dark = float3(.03, .025, .12), mid = float3(.13, .56, .49), light = float3(.83, .29, .72);
#elif A_STYLE == 28
    const float3 dark = float3(.02, .025, .12), mid = float3(.10, .43, .90), light = float3(.92, .30, .62);
#elif A_STYLE == 29
    const float3 dark = float3(.10, .012, .045), mid = float3(.49, .09, .19), light = float3(.97, .66, .49);
#elif A_STYLE == 30
    const float3 dark = float3(.08, .04, .005), mid = float3(.63, .32, .035), light = float3(1, .84, .41);
#else
    const float3 dark = float3(.025, .015, .13), mid = float3(.025, .42, .43), light = float3(.67, .10, .58);
#endif
    float t = .5 + .5 * sin(A_TAU * u + response.w * .12);
    float3 c = lerp(lerp(dark, mid, saturate(t * 2)), light, saturate(t * 2 - 1));
    if (controls.w > .5)
        c = c.gbr;
    if (controls.w > 1.5)
        c = lerp(c, float3(.70, .82, .94) * dot(c, float3(.25, .5, .25)), .68);
    return c;
}
float AGlow(float d, float w) {
    float a = max(fwidth(d), .0002);
    float q = abs(d) / max(w, .0001);
    return (1 - smoothstep(w, w + a, abs(d))) + .24 / (1 + q * q * .16);
}
float AFill(float d) {
    float a = max(fwidth(d), .0002);
    return 1 - smoothstep(-a, a, d);
}
float AStroke(float d, float w) {
    return 1 - smoothstep(w, w + max(fwidth(d), .0002), abs(d));
}
float ASeg(float2 p, float2 a, float2 b) {
    float2 d = b - a;
    return length(p - a - d * saturate(dot(p - a, d) / max(dot(d, d), .00001)));
}
float3 ABackdrop(float2 p, float u) {
    float halo = 1 / (1 + dot(p, p) * 1.6);
    return float3(.0006, .001, .002) + AHue(u) * halo * .018;
}
float3 ASpace(float2 p, float u) {
    float2 cloud = p + float2(sin(motion.x), cos(motion.y)) * .025;
    float mist = noise(cloud * 2.8 + 4.1) * noise(cloud * 6.2 + 7.3);
    float lane = exp(-pow(p.y - p.x * .25, 2) * 3);
    return ABackdrop(p, u) * .45 + AHue(u + .23) * mist * lane * .055 + starField(cloud, 27) * .30;
}
float3 AMetal(float3 n, float u, float roughness) {
    float3 light = normalize(float3(-.45, .65, 1));
    float spec = pow(saturate(dot(n, normalize(light + float3(0, 0, 1)))), lerp(100, 18, roughness));
    float stripe = pow(.5 + .5 * sin(n.y * 9 + n.x * 4 + phase.y), 6);
    return AHue(u) * (.12 + .55 * saturate(dot(n, light))) + float3(.9, .97, 1) * spec * .9 +
           AHue(u + .2) * stripe * .5;
}
float4 AOut(float3 c) {
    return float4(pow(saturate(1 - exp(-max(0, c) * controls.z)), 1 / 2.2), 1);
}
