// @effect 1128 | Arc Reactor
// @mode feedback
// @catalog 24 1 1
// @palettes Ion blue | Dragon fire | Chlorophyll
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Coil gap
// @control 2 0 0 0 0.25 2 0.01 1 0 | Persistence
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 67108864 65536
// @profile 1152 648 0 0 0 1 67108864 65536
// @profile 1920 1080 0 0 0 1 67108864 65536

// A giant Tesla discharge bridges two stacks of toroidal electrodes.
// The plasma follows the actual left and right waveforms, leaving a hot
// violet afterimage. Kicks pull the arcs apart and the upper bands branch.
#include "PrismStudio.hlsli"

float gap() { return min(1.39, .73 * viewport.z) * controls.x; }
float3 ion() { return tint(float3(.088,.41,1.8),float3(1.8,.19,.014),float3(.014,1.44,.43)); }
float3 arcs(float2 p) {
    float u = saturate(.5 + .5 * p.x / gap());
    float envelope = sin(PI * u);
    float2 lr = waveform(u);
    float t = phase.w;
    float amp = .46 + .84 * lowDrive();
    float3 plasma = ion(), hot = lerp(plasma.brg,plasma,.23 + .20 * sin(response.w));
    float3 col = 0;
    [unroll] for (int i = 0; i < 5; ++i) {
        float k = i - 2;
        float2 s = float2(u*6.3 + .31*t, 13.37*i + t*1.6);
        // A hierarchy of smooth displacements adds jagged side channels
        // without changing the endpoints attached to the two terminals.
        float bolt = silk(s) - .5 + .41 * (silk(3.2*s)-.5) + .19 * (silk(8*s)-.5);
        float signal = lerp(lr.x,lr.y,.25*i);
        float center = envelope * (k * (.19 + .11 * lowDrive()) +
                      amp * (.38 * bolt + .51 * signal + .057 * sin(9*u + t)));
        float d = p.y - center;
        float energy = .15 + .46 * band(.17*i) + .85 * midDrive();
        float3 dye = lerp(plasma,hot,.5 + .5 * sin(k*2.2 + u*4));
        float core = stroke(d,.0023 + .003 * energy);
        float flare = filament(d,.011) + .21 * filament(d,.049) + .04 * filament(d,.19);
        col += ((dye + .77) * 2.2 * core + dye * flare) * energy;
        float twig = d - envelope * (.07 + .25 * highDrive()) * (silk(s*2 + 14) - .28);
        col += (dye + .11) * filament(twig,.0022) * (.29 + 2 * highDrive());
    }
    return col * smoothstep(0,.085,gap() - abs(p.x)) * exp(-.19 * abs(p.y) / (.032 + envelope));
}
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float2 drift = float2(.04 * sin(11*p.y + phase.w),p.y * .64 + .12 * cos(8*p.x - phase.w));
    return float4(advectedLight(v.uv,drift * controls.x, arcs(p),7,7),1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float3 blue = ion();
    float3 col = arcs(p) + .63 * readLight(v.uv);
    // The coil is a set of elliptical rings seen from the side. Each ring's
    // near half occludes the previous turn and picks up the discharge.
    float x = abs(p.x) - gap();
    float y = p.y;
    float r = length(float2(x,y));
    col += blue * (.002 + .025 * lowDrive()) * exp(-abs(y)*3);
    col += blue * .018 * sq(silk(4*p + phase.y));
    // A pair of short-lived, expanding shock fronts leaves each contact.
    float wavefront = passingMark(r,strikes[0],2.3,.046);
    col += (blue + .14) * wavefront * (.31 + .48*lowDrive());
    float2 sparks = rotate(float2(x,y),phase.z*.43);
    sparks *= 14 / (.37 + .84*r);
    col += (blue + .46) * motes(sparks,1.7) * (.16 + 2.6*highDrive()) * exp(-2*r);
    float3 steel = float3(.35,.46,.6);
    [unroll] for (int i = 0; i < 9; ++i) {
        float h = .146 + i * .132;
        float2 q = float2((x - .062 - .094*i) * 2.55,y);
        float rim = length(q) - h;
        float d = abs(rim);
        float glint = pow(saturate(cos(3*angleOf(q) + phase.y)), 12);
        float3 body = steel * (.037 + .84 * filament(rim+.016,.012) + glint)
                    + blue * filament(rim-.027,.006) * (.47 + 2.7 * spectrumShape(.105*i));
        col = lerp(col,body,ink(d-.043));
        col += blue * .076 * filament(d,.069);
    }
    float flash = .44 + lowDrive() + highDrive();
    col += (blue + .53) * flash * (5 * filament(r,.036) + .29 * filament(r,.174));
    col += blue * filament(y,.0028) * exp(-abs(x)*3) * (1 + 3 * highDrive());
    return develop(col);
}
