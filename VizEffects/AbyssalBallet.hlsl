// @effect 1120 | Abyssal Ballet
// @mode direct
// @catalog 16 1 1
// @palettes Sea nettle | Coral light | Deep orchid
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Bell size
// @control 2 0 0 0 0.25 2 0.01 1 0 | Tentacle sway
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// Three glass jellyfish under shafts of surface light. A kick compresses each
// bell and sends a luminous wave down the trailing filaments. Vocals sway the
// tentacles, while cymbals reveal the luminous rim and its minute radial canals.
#include "PrismStudio.hlsli"

float3 nettle(float2 p, float seed, float3 cool, float3 fire) {
    float t = phase.w + seed;
    float kick = lowDrive(), voice = midDrive(), hiss = highDrive();
    float pulse = .11 * sin(t * 1.25) + .23 * kick;
    p.y -= .09 * sin(t) + pulse * .32;
    p.x /= 1 + pulse;
    float depth = max(0, -p.y);
    float x = p.x - depth * (.14 * sin(depth * 4 + t) + .13 * sin(t * .7)) * controls.y;
    float surge = passingMark(depth, strikes[0], 2.6, .14);
    float3 col = 0;
    // Project a curtain of separate sinusoidal splines. Inner arms have a
    // translucent ruffled skirt and shorter outer arms end in pinpricks.
    [unroll] for (int i = 0; i < 15; ++i) {
        float k = i / 7.0 - 1;
        float a = t + 5.8 * i;
        float reach = .58 + .74 * (.5 + .5 * sin(i * 33.1)) + .66 * (1 - abs(k));
        float s = depth / reach;
        float curl = sin(8 * depth + a) + .43 * sin(17 * depth - a);
        float axis = k * (.74 - .18 * sin(4 * depth + t)) +
                     (.045 + depth * (.09 + voice * .10)) * curl * controls.y;
        float d = abs(x - axis);
        float w = (.0041 + .007 * sq(1 - abs(k))) * (1.1 - saturate(s) * .72);
        float3 pigment = lerp(cool, fire, .5 + .47 * cos(i * 4 + depth * 5 - t));
        float beads = pow(.5 + .5 * sin(71 * depth - t * 3 + a), 6);
        float filamentLight = filament(d,w) * (.42 + beads * (.5 + hiss) + surge * 3) + .095 * filament(d, .035);
        filamentLight += .3 * filament(d - .033 * (1 + sin(depth * 36 + a)), .01) * (1 - abs(k));
        col += pigment * filamentLight * (1 - smoothstep(.73, 1, s));
    }
    col *= 1 - smoothstep(-.06, .1, p.y);
    // The near lip is a second arc. The inner ribs converge on the apex.
    float2 q = float2(p.x, p.y / (.74 - pulse * .65));
    float az = angleOf(q);
    float r = length(q);
    float edgeD = r - .82 + .012 * cos(az * 20 + t);
    float rim = p.y + .13 * (1 - sq(p.x / .82)) + .031 * cos(27 * p.x + t);
    float shell = max(edgeD, -rim);
    float z = sqrt(saturate(1 - sq(r / .83)));
    float rib = sin(15 * atan2(p.x, z + .001) + 2.4 * z + .28 * sin(t));
    float freckles = smoothstep(.72, .89, silk(q * 40 + z * 2));
    float3 jelly = lerp(fire, cool, smoothstep(-.10, .37, p.y + .1 * rib));
    col += jelly * (.075 + .25 * (1 - z) + .14 * rib * rib + .23 * filament(rib,.14)
                  + freckles * (.55 + hiss * 3)) * ink(shell);
    col += jelly * (.75 * filament(shell,.023) + .18 * filament(shell,.125)) * (1 + voice);
    col += (jelly + .42) * stroke(shell, .005) * (1 + 2 * hiss);
    col += fire * (1 + kick * 2.3) * exp(-7 * dot(p, p)) * (.4 + .45 * cos(13 * r - t));
    return col;
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float t = phase.y;
    float rays = silk(float2((p.x + .35 * p.y) * 7, t * .55));
    float3 sea = tint(float3(.004,.18,.24), float3(.14,.036,.075), float3(.028,.022,.24));
    float3 col = .54 * sea * exp(1.55 * (p.y - .43)) * (.12 + 1.85 * rays * rays);
    float3 blue = tint(float3(.055,.87,1.6), float3(1.6,.31,.09), float3(.48,.18,1.85));
    float3 hot = tint(float3(1.65,.055,.42), float3(.02,1.07,.98), float3(1.45,.13,.83));
    blue = lerp(blue, blue.bgr, .13 + .13 * sin(response.w));
    float aspect = min(1, viewport.z * 1.13);
    float2 q = p / (controls.x * aspect);
    col += .64 * nettle(rotate(q - float2(-1.25, .08 + .22 * cos(t)), .30) / .50, 7, hot, blue);
    col += .79 * nettle(rotate(q - float2(1.24, .55 + .12 * sin(t)), -.25) / .57, 2, blue, hot);
    col += nettle(rotate(q - float2(.13 * cos(t), .34), .23 * sin(phase.x)), .4, blue, hot);
    col += (.24 + 1.2 * highDrive()) * blue * motes(rotate(p, .61) * 10 - float2(.34, .61) * phase.z, 1.35);
    return develop(col);
}
