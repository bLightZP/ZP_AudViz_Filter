// MIT License
//
// Copyright (c) 2026 Juan Villacorta
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// @effect 1117 | Liquid Chrome
// @mode feedback
// @catalog 1 8 1
// @palettes Cobalt furnace | Ultraviolet | Verdigris
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Afterimage
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 50331648 16777216
// @profile 1024 576 0 0 0 1 50331648 16777216
// @profile 1600 900 0 0 0 1 50331648 16777216

// Liquid Chrome
// Polished liquid buckles into ribbons of reflected ultramarine, amber and ivory. A travelling stereo wave deposits fresh color into the moving surface.
// Native-resolution composition over a separately advected HDR light history.
// Bass folds the metal, midrange drives the warp, and treble etches the fine surface ridges.

#include "OpticalHistory.hlsli"

// The radial zoom, angular rotation, RGB oscillator and orbit come from
// Juan Villacorta's Liquid Chrome preset for Audiofilus.
// The relief material, stereo emitters and studio reflections are native.
float clockPhase() {
    return phase.w;
}
float2 chromeUV(float2 uv) {
    return (uv - .5) * float2(viewport.z, 1) * 2;
}
// Cross two rippling height fields to produce a continuous surface for the reflection pass.
float marbling(float2 p) {
    float t = clockPhase(), bass = lowDrive(), mid = midDrive();
    p = rotate(p, .21 * sin(t * .17));
    float2 tide = float2(sin(p.y * 2.35 + t * .34), cos(p.x * 1.76 - t * .22));
    p += tide * (.50 + .26 * mid);
    p += .21 * float2(sin(4.6 * p.y + .9 * sin(p.x * 3 + t * .46)), cos(4.1 * p.x - t * .45));
    return 2.8 * p.x + 1.9 * p.y + 1.1 * sin(3.4 * p.y - t * .41) + .8 * sin(2.7 * p.x + t * .31) +
           bass * .53 * tide.y;
}
float3 pigment(float2 uv) {
    float t = clockPhase();
    float2 p = chromeUV(uv) / controls.x;
    float2 orbit = .4 * float2(sin(t * .41) * viewport.z, cos(t * .29));
    float2 d = p - orbit;
    float a = angleOf(d) / 6.283185 + .5;
    float ring = length(d) - (.60 + .27 * lowDrive() + prismWave(a) * (.13 + .25 * midDrive()));
    float3 dye = .5 + .5 * sin(t * .6 + float3(0, 2.1, 4.2));
    float ribbon = filament(ring, .021 + .026 * highDrive());
    float fold = marbling(p);
    float seam = filament(sin(fold * 2.2 + 1.1 * sin(p.y * 3)), .085);
    return dye * ribbon * 2.5 +
           lerp(float3(.026, .10, .85), float3(1.22, .08, .015), .5 + .5 * sin(fold * .75)) * seam * .57;
}
float4 update_ps(Vertex v) : SV_TARGET {
    // Transport yesterday's light backwards through the polar warp; the exponent converts per-frame decay to elapsed time.
    float t = clockPhase(), dt = viewport.w;
    float2 p = chromeUV(v.uv);
    float rad = length(p), ang = angleOf(p);
    float zoom = 1.005 + .04 * sin(rad * 10 - t * 3) * (.5 + .5 * sin(t * .25));
    float rot = .015 * sin(ang * 3 + t);
    float warp = 1.2 + .8 * (midDrive() * 2 - 1);
    float n = dt * 30;
    float2 source = rotate(p * exp2(-log2(zoom) * n), rot * n);
    source += dt * warp * .22 * float2(sin(p.y * 3 + t), cos(p.x * 3 - t * .63));
    float2 uv = frac(.5 + .5 * source / float2(viewport.z, 1));
    float3 memory = readLight(uv) * pow(.985, n / controls.y);
    return float4(min(5, memory + pigment(v.uv) * (1 - exp(-dt * 3.2))), 1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = chromeUV(v.uv) / controls.x;
    float f = marbling(p), t = clockPhase();
    float3 echo = readLight(v.uv);
    // Derive the metal normal from the full-resolution height. Differentiating
    // an upsampled FP16 light buffer etched little blocks into specular edges.
    float height = sin(f) + .215 * sin(3 * f + p.y);
    float pixel = 2 / (viewport.y * controls.x);
    float3 normal = normalize(float3(-ddx(height), -ddy(height), pixel * 4.3));
    float3 r = reflect(float3(0, 0, -1), normal);
    float horizon = r.y + .32 * r.x + .21 * sin(2.8 * r.x + t * .17);
    float sheet = smoothstep(.02, .15, horizon) * (1 - smoothstep(.43, .58, horizon));
    float softbox = filament(horizon + .32, .050);
    // The reflected view ray chooses a band of studio light. Add thin wires after shading to preserve their edges.
    float3 enamel = lerp(float3(.001, .012, .052), float3(.014, .16, .38), smoothstep(-.6, .39, horizon));
    float dye = .5 + .5 * sin(f * .53 + t * .12 + 1.1 * midDrive());
    enamel += sheet * lerp(float3(.01, .36, 1.20), float3(1.60, .18, .012), smoothstep(.25, .74, dye));
    enamel += float3(1.5, 1.05, .66) * softbox * (.65 + .75 * lowDrive());
    float wire = filament(sin(7 * f + .6 * sin(f * 3) + highDrive() * .78), .085 + .08 * highDrive());
    enamel += wire * lerp(float3(.08, .37, .69), float3(1.05, .51, .085), dye) * (.23 + .74 * highDrive());
    return exposeGlass(enamel + echo * .28 + pigment(v.uv) * .65);
}
