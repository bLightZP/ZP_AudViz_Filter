// @effect 1122 | Nova Cascade
// @mode feedback
// @catalog 18 3 1
// @palettes Citrine | Arctic | Raspberry
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Burst size
// @control 2 0 0 0 0.25 2 0.01 1 0 | Trail length
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 67108864 65536
// @profile 1152 648 0 0 0 1 67108864 65536
// @profile 1920 1080 0 0 0 1 67108864 65536

// A supernova ejects individual incandescent comets. Polar coordinates
// let a pixel find its own strand in each shell instead of scanning particles.
// Bass ejects shells, mids curl the paths and high notes split out sparks.
#include "PrismStudio.hlsli"

float2 focus() { return float2(.22 * cos(phase.y), .16 * sin(phase.z)); }
float3 fireworks(float2 p) {
    float r = length(p) + .0001, a = angleOf(p);
    float beat = lowDrive(), mids = midDrive(), air = highDrive();
    float hit = passingMark(r, strikes[0], 3.7, .095);
    float hue = .12 * response.w + tint(0, .51, .91).r - .22;
    float3 col = 0;
    [unroll] for (int j = 0; j < 6; ++j) {
        float f = j;
        float lanes = 41 + 19 * f;
        float spin = (f - 2.5) * .22;
        float angle = a + spin * (r + .55 * phase.z) + .16 * sin(4 * r + phase.w + f) * (.36 + mids);
        float ray = lanes * angle / TAU;
        float index = floor(ray);
        float rnd = dust(float2(index - lanes * floor(index / lanes), f));
        float crossRay = (frac(ray) - .5) * TAU * r / lanes;
        float age = frac(phase.w * (.20 + .033 * f) + rnd + .17 * f);
        float head = .018 + age * age * 2.34 + .18 * beat;
        float along = r - head;
        float radius = .001 + .004 * rnd + .001 * f;
        float tail = exp(-abs(along) / (along < 0 ? .063 + .218 * age : radius));
        float streak = filament(crossRay, radius) * tail;
        float glare = exp(-85 * abs(crossRay) - 20 * abs(along));
        float3 dye = spectrum(hue + .076 * f + .14 * sin(a * 3 + phase.y) + .078 * rnd);
        float light = .32 + 2.6 * air + 2.15 * band(rnd);
        col += ((dye + .48 * exp(-abs(along) * 110)) * streak + .19 * dye * glare)
             * (.17 + 1.3 * rnd) * light * (1 - smoothstep(.87,1,age));
    }
    float wave = r - .39 - beat * .21 - .15 * prismWave(a / TAU) - .07 * cos(a * 8 + phase.w);
    float3 plasma = spectrum(hue + .2 + .15 * cos(a * 3 + phase.y));
    col += plasma * (filament(wave,.006) * 2 + filament(wave,.047) * .33 + hit * (.42 + mids));
    col += float3(1,.58,.22) * (.09 + beat * .76) * exp(-r * 6);
    col += (1 + beat * 4) * float3(1,.82,.56) * filament(r,.021);
    return col;
}
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = (plane(v.uv) - focus()) / controls.x;
    float2 wind = p * (.32 + lowDrive()) + float2(-p.y,p.x) * .28 * sin(phase.y);
    // Drain history at the borders. Color persists only behind moving streaks.
    return float4(advectedLight(v.uv, wind * sq(controls.x), fireworks(p), 4.6, 9), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = (plane(v.uv) - focus()) / controls.x;
    float3 color = .87 * fireworks(p) + .38 * readLight(v.uv);
    color += float3(.036,.028,.09) * sq(silk(3 * p + phase.x));
    return develop(color);
}
