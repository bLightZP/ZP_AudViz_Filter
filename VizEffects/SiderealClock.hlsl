// @effect 1127 | Sidereal Clock
// @mode direct
// @catalog 23 8 1
// @palettes Breguet | Verdigris | Midnight
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Gear size
// @control 2 0 0 0 0.25 2 0.01 1 0 | Engraving
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// An open astronomical watch. Every wheel is cut from a distance field,
// including the teeth, spokes, bevels, winding holes and ruby bearings.
// The drive ratio is reciprocal to tooth count. Bass winds the spring,
// mids race along the dial and cymbals sweep the brushed metal highlights.
#include "PrismStudio.hlsli"

float3 metal() {
    return tint(float3(1.19,.62,.177),float3(.072,.83,.67),float3(.36,.58,.95));
}
float3 wheel(float3 under, float2 p, float radius, float teeth, float drive, float key) {
    float2 q = p / radius;
    float r = length(q), a = angleOf(q) + drive / teeth;
    float tooth = cos(a * teeth);
    float rim = r - 1 - clamp(tooth * 1.4,-1,1) * 1.25 / teeth;
    // Triangular pierced windows lie between a heavy rim and stepped hub.
    float spoke = abs(sin(a * 4)) * r - .072;
    float web = min(max(.77-r,rim),max(spoke,r-.81));
    float d = min(web,r-.309);
    float holes = length(r * dir((frac(a * 16 / TAU)-.5) * TAU / 16) - float2(.864,0)) - .047;
    d = max(d,-holes);
    float3 gold = metal(), white = lerp(float3(1.3,1.06,.68),float3(.71,.96,1.3),.23+.2*sin(response.w));
    float light = .5 + .5 * cos(2*angleOf(q) - phase.z - key + 1.12 * midDrive());
    float grain = cos(347*r) * saturate(1 - 75*fwidth(r));
    float3 surface = gold * (.08 + 1.13 * sq(light) + .047 * grain);
    float2 grad = safeUnit(float2(ddx(d), ddy(d)));
    float spec = saturate(dot(grad,dir(phase.y + key)));
    surface *= .53 + .47 * smoothstep(0,.026,-d);
    surface += white * filament(d+.015,.015) * (.15 + (1.28 + 1.13 * highDrive()) * spec);
    surface *= 1 - .72 * ink(abs(r-.946)-.009);
    surface += white * stroke(r-.792,.006) * (.23 + light);
    float mark = stroke(sin(8*a),.064) * ink(abs(r-.665)-.079);
    surface += gold * controls.y * mark * (1 + highDrive()*2);
    float3 col = lerp(under * (.22 + .78 * smoothstep(0,.12,d)),surface,ink(d));
    // Domed jewel with an off-axis reflected softbox and a double gold bezel.
    float3 jewel = tint(float3(1.3,.014,.051),float3(.017,.36,1.3),float3(.82,.05,1.34));
    col = lerp(col,jewel * (.06 + sq(r*5) + lowDrive()) + white * filament(length(q-float2(.057,.065)),.026),ink(r-.176));
    col += gold * (stroke(r-.208,.013) + stroke(r-.267,.006)) * (1 + light);
    return col;
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = rotate(plane(v.uv), .095 * sin(phase.y)) / controls.x;
    float t = phase.w * 3 + .89 * lowDrive();
    float r = length(p), a = angleOf(p);
    float3 gold = metal();
    float3 col = float3(.005,.012,.025) * (1 + silk(8*p));
    // Distant orbit tracks and an escapement show through the spoke cutouts.
    float orbit = length(p - float2(.21,.078));
    col += gold * (.075 * aaGrid(orbit * 12 - phase.y,.014) + .042 * motes(p*17,2));
    col += float3(.013,.21,.32) * (.4 + midDrive()) * exp(-4 * abs(orbit-.56));
    float2 tile = frac(p * float2(1.19,1.12)) - .5;
    col = wheel(col,tile,.43,28, -t * .68,2) * .18;
    float2 side = float2(abs(p.x), p.y * sign(p.x));
    col = wheel(col,side - float2(1.43,.598),.352,22,t,1.6);
    col = wheel(col,side - float2(.67,.786),.288,18,t,1);
    col = wheel(col,side - float2(1.15,-.19),.48,30,-t,.5);
    col = wheel(col,p,.688,43,t,0);
    // The outer dial sits above the gears. A moving jewel traces the measure.
    float ticks = abs(frac(a * 120/TAU + .5)-.5);
    float major = stroke(sin(10*a), .085);
    float dial = stroke(r-.854,.007) + stroke(r-.949,.004);
    dial += ink(ticks-.10) * ink(abs(r-.916)-.015-.034*major);
    float sweep = sq(saturate(cos(2*a - phase.w)));
    col += gold * dial * (.49 + sweep * (1.15 + 3 * midDrive()));
    // The inner chapter ring is a circular spectrum meter. Each of the
    // 64 brass pins is driven by its own band, mirrored about twelve o'clock.
    float pin = a*64/TAU + .5;
    float hz = .5 - .5 * sin(floor(pin)*TAU/64);
    float lift = .022 + .097 * spectrumShape(hz) + .041 * midDrive();
    float notch = max(abs(frac(pin)-.5)-.175, abs(r-.809-lift*.5)-lift*.5);
    col += (gold + float3(.12,.19,.25)) * ink(notch) * (.24 + 1.43*midDrive());
    float jewel = length(p - .85 * dir(phase.w * .6));
    col += (gold + .65) * (2 * filament(jewel,.032) + .15 * filament(jewel,.16)) * (1 + highDrive()*2);
    return develop(col);
}
