// @effect 1130 | Infinity Glass
// @mode direct
// @catalog 26 3 1
// @palettes Oil slick | Sunstone | Glacier
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Tube radius
// @control 2 0 0 0 0.25 2 0.01 1 0 | Refraction
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// A single closed, iridescent glass trefoil. Two turns in the image plane
// carry three lobes in depth. Project onto both windings, then choose the
// nearest tube surface per pixel, so every crossing has an over and under.
// Bass thickens the glass, mids twist its fluting, treble fires the caustics.
#include "PrismStudio.hlsli"

float3 spine(float a) {
    float u = 1.5*a + .43 * phase.z;
    float r = .826 + (.329 + .039 * sin(phase.y)) * cos(u);
    return float3(r * dir(a), .364 * sin(u));
}
// Find the closest position along one winding with bounded tangent steps.
// Analytic derivatives keep the material stable as the knot turns.
float nearest(float2 p, float a) {
    [unroll] for (int j=0; j<3; ++j) {
        float u = 1.5*a + .43*phase.z;
        float h = .329 + .039*sin(phase.y);
        float2 x = dir(a);
        float r = .826 + h*cos(u);
        float2 tangent = r * float2(-x.y,x.x) - 1.5*h*sin(u)*x;
        a += clamp(dot(p-r*x,tangent)/dot(tangent,tangent),-.46,.46);
    }
    return a;
}
float3 glass(float a, float2 delta, float thick) {
    float3 center = spine(a);
    float3 tangent = safeUnit(spine(a+.004) - spine(a-.004));
    float2 normal2 = safeUnit(float2(tangent.y,-tangent.x));
    float h = clamp(dot(delta,normal2) / thick, -.999,.999);
    float curve = asin(h);
    float u = 3.5*a + phase.w + 1.6 * midDrive();
    // A twisted bundle of fine internal dichroic foils, seen in refraction.
    float refraction = curve * (1.2 + .6*controls.y) + .28 * sin(u + 5*h);
    float foil = 9*refraction + 2*u;
    float grooves = cos(7*foil) * saturate(1 - 2*fwidth(foil));
    float shift = tint(0,.12,.49).r + response.w * .13;
    float3 film = spectrum(shift + .11 * refraction + .16 * sin(2.5*a + .714*phase.w + curve) + a/TAU);
    float3 edgeColor = spectrum(shift + .49 + .19 * sin(u + curve));
    float3 pigment = lerp(film,edgeColor,.5 + .5 * sin(foil));
    float3 n = float3(normal2*h,sqrt(saturate(1-h*h)));
    float3 refl = reflect(float3(0,0,-1),n);
    float env = dot(refl, safeUnit(float3(.6*cos(phase.x),.75,.3)));
    float spec = filament(abs(env)-.56,.057) + .24 * filament(env-.15,.14);
    float lcd = .5 + .5 * cos(foil + 1.7*sin(3*u));
    float3 col = pigment * (.048 + .85 * lcd*lcd + .17 * grooves + .22*center.z);
    col += film * (.08 + .7 * midDrive()) * filament(sin(foil),.16);
    col += (.21 + edgeColor) * spec * (1.2 + 3*highDrive());
    col += (film + .31) * (filament(abs(h)-.92,.027) + .47*filament(abs(h)-.79,.03));
    col += float3(.71,.91,1) * stroke(abs(h)-.974,.009) * 1.5;
    return max(col,0);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    p.x /= 1 + .21 * smoothstep(1,1.8,viewport.z);
    p = rotate(p,.17*phase.z + .29*sin(phase.x));
    float thick = (.219 + .068 * lowDrive()) * controls.x;
    float a = angleOf(p);
    float2 arc = float2(nearest(p,a),nearest(p,a+TAU));
    float3 c1 = spine(arc.x), c2 = spine(arc.y);
    float2 d = float2(length(p-c1.xy),length(p-c2.xy));
    float2 z = float2(c1.z,c2.z) + sqrt(max(0,thick*thick-d*d));
    float3 front = glass(arc.x,p-c1.xy,thick);
    float3 back = glass(arc.y,p-c2.xy,thick);
    float2 outside = d - thick;
    float3 room = float3(.004,.005,.019) + .09 * spectrum(.14*response.w+.6) * exp(-abs(min(outside.x,outside.y))*6);
    // A bounded pixel footprint avoids spurious coverage along the atan2 branch cut.
    float aa = 1.55 / viewport.y;
    float2 cover = 1 - smoothstep(-aa,aa,outside);
    float3 low = lerp(room,back,cover.y);
    float3 high = lerp(room,front,cover.x);
    return develop(z.x > z.y ? lerp(low,front,cover.x) : lerp(high,back,cover.y));
}
