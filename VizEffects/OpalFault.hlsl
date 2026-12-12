// @effect 1126 | Opal Fault
// @mode direct
// @catalog 22 7 1
// @palettes Malachite | Fire agate | Peacock ore
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Magnification
// @control 2 0 0 0 0.25 2 0.01 1 0 | Strata
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// A moving cross-section of a geode. The same folded scalar field drives
// band placement, gold seams and reflected light. Strong lows split the ore,
// mids ripple the strata, treble illuminates the exposed crystal facets.
#include "PrismStudio.hlsli"

float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = rotate(plane(v.uv), .32 + .3 * sin(phase.x)) / controls.x;
    float bass = lowDrive(), mids = midDrive(), air = highDrive();
    float t = phase.y, s = phase.z;
    // A low-frequency flow field controls the silhouette. Keep the fine
    // turbulence small so the polished edges remain legible at full size.
    float2 q = p + .21 * float2(sin(2*p.y + t),cos(2*p.x - t));
    float2 flow = float2(silk(q*1.52 + .23*s), silk(q*1.76 - .21*s));
    float2 warp = q + (.52 + .13*mids) * (flow - .5);
    float2 z = warp * float2(.7,1.12);
    float r = length(z);
    float f = .59 * r + .44 * silk(warp*2.6 + .17*s) + .08 * silk(warp*6 - .21*t)
            + .014 * silk(p*18) + .003 * silk(p*61);
    f += .023 * sin(16 * f - phase.w) * mids;
    float strata = (f - .041 * bass) * (6 + 4 * controls.y) - .5 * t;
    float u = frac(strata);
    float vein = abs(u - .5);
    float detail = sin(strata * 51 + 3 * sin(9 * strata));
    float3 deep = tint(float3(.001,.012,.019),float3(.048,.004,.012),float3(.008,.009,.075));
    float3 jade = tint(float3(.018,.69,.47),float3(1,.13,.012),float3(.13,.04,.96));
    float3 sky = tint(float3(.38,.91,.86),float3(1.3,.74,.32),float3(.01,1.1,.87));
    float3 gold = float3(1.7,.81,.17);
    float dye = .5 + .5*cos(8.7*f + response.w + 1.25*sin(3*strata));
    float3 color = lerp(deep,jade,sq(dye)) * (.17 + .84 * smoothstep(.04,.45,vein));
    color = lerp(color,sky,.69 * filament(vein-.241,.054));
    color *= .86 + .25 * detail * saturate(1 - fwidth(strata) * 13);
    // Use a shallow embossed normal for the veins. The specular streak moves
    // across the relief with the music instead of brightening the full frame.
    float2 grad = float2(ddx(f), ddy(f)) * viewport.y;
    float3 n = safeUnit(float3(grad * sin(6.28 * strata), 1.5));
    float glint = pow(saturate(dot(n,safeUnit(float3(dir(t)*.72,1)))), 32);
    float goldMask = ink(vein - .016 - .029 * silk(p*45));
    color += gold * (goldMask * (.51 + glint*5 + .31 * detail + 1.44 * air) + .87 * stroke(vein-.104,.007));
    color += sky * glint * (.27 + 2 * air) + .036 * gold * filament(vein,.11);
    // The cracked center is a bed of tiny triangular crystal faces.
    float gap = f - .375 - .09 * bass;
    float2 cut = (p + .11 * flow) * float2(45,36);
    cut.x += .5 * cut.y;
    float face = dust(floor(cut) + 7 * step(1,frac(cut.x)+frac(cut.y)));
    float flash = pow(saturate(cos(face * TAU + s + r*7)), 27);
    float3 quartz = lerp(deep,sky, .37 * pow(face,4)) + (sky+.3) * flash * (.11 + air*2);
    color = lerp(quartz,color,smoothstep(-.012,.016,gap));
    color += gold * (1 + 2 * bass) * filament(gap, .006);
    return develop(color);
}
