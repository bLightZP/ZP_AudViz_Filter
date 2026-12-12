// @effect 1129 | Cut Paper Sky
// @mode direct
// @catalog 25 2 1
// @palettes Apricot | Polar twilight | Spring
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Opening
// @control 2 0 0 0 0.25 2 0.01 1 0 | Parallax
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// A tunnel through stacked, hand-cut sheets of colored paper. Each opening
// has a different silhouette. Kick drums part the layers, the midrange steers
// their parallax, and high notes light tiny star-shaped perforations.
#include "PrismStudio.hlsli"

float3 paperDye(float t) {
    float3 nearEdge = tint(float3(.018,.013,.096),float3(.005,.013,.085),float3(.005,.058,.055));
    float3 mid = tint(float3(.93,.055,.11),float3(.051,.24,1.13),float3(.019,.52,.28));
    float3 inside = tint(float3(1.85,.84,.21),float3(.22,1.36,1.4),float3(1.2,1.42,.25));
    return palette(t,nearEdge,mid,inside);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float t = phase.y;
    float low = lowDrive(), mid = midDrive(), high = highDrive();
    float2 focus = float2(.29 * cos(t), .17 * sin(phase.z)) * controls.y;
    float2 q = p - focus;
    // Backlight with a crescent cut out of a bright circular sun.
    float3 dusk = tint(float3(.08,.014,.12),float3(.005,.015,.135),float3(.014,.085,.075));
    float3 col = dusk + paperDye(.76) * .24 * exp(-5 * abs(q.y+.26));
    float moon = max(length(q) - .214, .181 - length(q - .092 * dir(phase.z)));
    col += float3(3.45,3.08,2.6) * (ink(moon) + .13 * filament(moon,.087));
    float2 samples = p * 8 + float2(.1,-.04) * phase.z;
    float2 cell = floor(samples);
    float2 star = frac(samples) - .21 - .58 * float2(dust(cell),dust(cell+15));
    float spikes = abs(star.x * star.y);
    float cut = max(length(star) - .14, spikes - .0026);
    float sparkle = ink(cut) * smoothstep(.63,.85,dust(cell+37));
    col += float3(1.8,.96,.51) * sparkle * (1 + 2*high);
    // Sawtooth cuts make little pine trees on three layers of distant hills.
    [unroll] for (int hill=0; hill<3; ++hill) {
        float x = q.x + .053 * phase.y * (1 + hill);
        float ridge = q.y + .16 + .072*hill + .061*sin(7*x+hill*4) + .034*cos(11*x);
        float seed = dust(float2(floor(27*x),hill));
        float h = .027 + seed * .093;
        float tip = abs(frac(27*x)-.5) * .21 + ridge - h;
        float tree = max(tip - .016 * frac(ridge*75), -ridge);
        float3 shade = lerp(dusk*2, float3(.008,.004,.036),hill*.48);
        col = lerp(col,shade,ink(min(tree,ridge)));
    }
    // Place paper from back to front. Evaluate the shadow on the sheet
    // immediately underneath, then draw a narrow highlight on the cut edge.
    [unroll] for (int i = 0; i < 12; ++i) {
        float k = i/11.0;
        float2 c = p - focus * (1 - k) + .148 * k * dir(.79*i + phase.z) * controls.y;
        c.x /= 1 + .37*k;
        float a = angleOf(c);
        float radius = (.355 + 1.12*k) * controls.x;
        float bandLight = spectrumShape(.075 + .78 * k);
        float waviness = .092 * sin(3*a + .5*i + phase.z) + .067 * cos(5*a - .44*i + t);
        waviness += .034 * sin(9*a + i + phase.w*.7) + .017 * sin(14*a - .4*i + t);
        float d = radius * (1 + waviness * (.85 + .33 * mid)) - length(c);
        d += .094 * low + .083 * bandLight + .032 * prismWave(a / TAU + i*.05);
        float relief = exp(-max(d,0)*26);
        float light = .56 + .25*cos(a - phase.x) + .34*bandLight;
        float3 layer = paperDye(saturate(1.01-k + .063*sin(response.w + k*3))) * light;
        float holes = sparkle * step(.39, dust(cell+91*i)) * smoothstep(.03,.10,-d);
        float3 starColor = float3(1.9,.93,.37);
        layer += starColor * holes * (.37 + 2 * high);
        layer += paperDye(1) * .12 * exp(-abs(d)*14) * (1 + mid);
        col *= 1 - .71 * relief;
        col = lerp(col, layer, ink(d));
        col += float3(1.5,.85,.44) * (.23 + 1.07*high) * stroke(d,.0023);
    }
    col *= .94 + .12 * dust(floor(v.position.xy));
    return develop(col);
}
