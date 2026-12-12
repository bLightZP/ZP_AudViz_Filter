// @effect 1121 | Vermilion Tide
// @mode direct
// @catalog 17 2 1
// @palettes Vermilion | Peacock | Aubergine
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Sun radius
// @control 2 0 0 0 0.25 2 0.01 1 0 | Sea swell
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// A woodblock seascape printed in indigo, gold and red. Each rolling swell
// has its own slice of the spectrum. The kick swells the sun and the stereo
// waveform breaks along the wave crests as a line of bright sea spray.
#include "PrismStudio.hlsli"

float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float beat = lowDrive(), voice = midDrive(), air = highDrive();
    float t = phase.z;
    float3 paper = tint(float3(1,.77,.46), float3(.56,1,.86), float3(.94,.72,.86));
    float3 red = tint(float3(1.55,.042,.008), float3(.005,.46,.54), float3(.56,.014,.16));
    float3 gold = float3(1.7,.76,.16);
    float3 deep = tint(float3(.004,.027,.065), float3(.006,.032,.023), float3(.045,.009,.052));
    float3 blue = tint(float3(.012,.31,.34), float3(.09,.32,.12), float3(.23,.048,.18));
    float2 disc = p - float2(.17 * viewport.z, .275 + .042 * sin(phase.x));
    float sun = length(disc) - controls.x * (.538 + beat * .095);
    float a = angleOf(disc);
    // Fine expanding engraved rays fan out behind the flat sun.
    float rays = aaGrid(a * 24 / PI + .18 * sin(t), .035);
    float3 col = paper * (.83 + .21 * p.y + .17 * rays);
    col = lerp(col, red * (.77 + .63 * disc.y + .31 * voice) + .16 * gold * smoothstep(.1,.6,-disc.y), ink(sun));
    col += gold * (.36 + air) * stroke(sun - .024, .006);
    col += gold * passingMark(max(0,sun), strikes[0], 1.4, .035) * .7 * step(0,sun);
    // Tapered horizontal clouds cut through the solar disk.
    float2 sky = float2(p.x * .9 + t * .105, p.y * 13);
    float cloud = silk(sky) + .31 * silk(sky * 2.2);
    col = lerp(col, paper * 1.5, .66 * smoothstep(.75,.83,cloud));
    // A loose flock of brush-stroke swallows glides across the clouds.
    // Mirror the wing curve, then thin the ink towards the tip.
    [unroll] for (int bird = 0; bird < 8; ++bird) {
        float b = float(bird);
        float2 center = float2(-.83 + .54 * sin(phase.y*.56) + b*.156,
                              .71 -.12*sin(b*1.31 + .23*t) - .024*b);
        float2 wing = rotate(p - center, .27*cos(b*3.14 + t*.64)) / (.074 + .033*cos(b*3));
        float span = abs(wing.x);
        float flap = .27 + .31*sin(phase.w*2 + b);
        float curve = wing.y - (.59 * sin(2.7 * span) * flap + .18 * span);
        float mark = max(span - 1, abs(curve) - .093 * (1 - span));
        col = lerp(col,deep*.46,ink(mark));
    }
    // Fold the coordinate field around two moving vortices. All contour
    // lines share the deformation, giving the breakers their hooked tips.
    [unroll] for (int i = 0; i < 5; ++i) {
        float f = float(i);
        float u = p.x * (.97 + .095*cos(f*3.7)) + .31 * t * (1 + .13 * f);
        float b = spectrumShape(.045 + f * .162);
        float y0 = .022 - f * .23;
        float2 q = p - float2(0,y0);
        float swell = (.155 + .16 * voice + .13 * b + .044 * sin(f*3.9+t*.44)) * (.5 + .5 * controls.y);
        float wind = .23 * sin(phase.y + f * 1.77);
        float2 curl = float2(frac((u * 2.9 + f * 2.13) / TAU + .25) - .5, 0);
        curl = float2(curl.x * TAU / 2.9, q.y - swell * .63);
        float2 bend = rotate(curl, (-2.53 - .32 * sin(f*2.58 + .43*t)) * exp(-dot(curl,curl) * 8)) - curl;
        float x = u + bend.x + wind * .27;
        float d = q.y + bend.y - swell * sin(x * 2.9 + f * 2.13) - .038 * sin(9*x + t + f);
        float foam = d - (.014 + .065 * air) * prismWave(v.uv.x + .13 * f);
        float ridges = d * (21 + 2 * f) + .38 * sin(11 * x + f);
        float3 body = lerp(deep, blue, .19 + .72 * exp(-abs(d) * 6));
        body *= .64 + .28 * sin(d * 39 + response.w) + b * .65;
        body += paper * (.16 + .27 * voice) * aaGrid(ridges, .055) * smoothstep(-.52, 0, d);
        body += gold * stroke(d + .034, .003) * (.58 + beat);
        col = lerp(col,body,ink(d));
        float lace = silk(p * 49 + float2(t * 1.7, f));
        col = lerp(col, paper * (1.3 + 1.7 * air), ink(abs(foam) - (.004 + .049 * sq(lace))));
        col += paper * motes(float2(x,q.y) * 19, 2.8) * exp(-abs(foam - .046) * 11) * (1 + 4 * air);
    }
    col *= .93 + .14 * dust(floor(v.position.xy));
    return develop(col);
}
