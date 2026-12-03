// @effect 1118 | Endless Brocade
// @mode direct
// @catalog 2 8 1
// @palettes Peacock brass | Orchid enamel | Copper silk
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Weave density
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 40 12 0 0 134217728 1048576
// @profile 0 0 56 16 0 0 134217728 1048576
// @profile 0 0 72 20 0 0 134217728 1048576

// Endless Brocade
// A peacock-feather brocade passes through two optical vanishing points in an endless spiral of jade, lapis and brass.
// Native-resolution analytic composition.
// Bass shifts the weave and opens feather edges, mids bend the quills and treble runs gold down the eyes.

#include "OpticalHistory.hlsli"
#include "TransientMarks.hlsli"

// The angle winds an integer number of weave repeats about either focus.
// Both sides of the branch cut therefore meet on the same feather and dye.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = opticalPlane(v.uv);
    float2 focus = float2(.70 + .20 * cos(phase.x * .72), .32 * sin(phase.y * .53));
    float2 left = p - focus, right = p + focus;
    float l2 = max(.000001, dot(left, left)), r2 = max(.000001, dot(right, right));
    float octave = .5 * log2(l2 / r2);
    // The angle between the two focus vectors and their log-distance ratio form a repeating fabric atlas.
    float turn = angleOf(float2(dot(left, right), left.y * right.x - left.x * right.y)) / 6.283185;
    float bass = lowDrive(), mid = midDrive(), high = highDrive();
    float slide = phase.z * .39 + .18 * bass;
    float2 atlas = float2(1.60 * octave + 2 * turn - slide, 6 * turn - .83 * octave + phase.y * .23);
    atlas.y += .22 * sin(atlas.x * 3.141593 + phase.x) + .15 * mid * sin(2 * 3.141593 * turn * 2 + phase.y);
    float2 tile = floor(atlas);
    float stagger = frac(tile.y * .5) * .82;
    float u = frac(atlas.x + stagger);
    float y = 2 * frac(atlas.y) - 1;
    // Fold the quill into a curved paisley. Successive rows face inwards.
    float flip = 1 - 4 * frac(.5 * tile.y);
    float x = (u - .5) * 2;
    float curve = .26 * sin(3.141593 * u) * flip * (1 - y * y);
    float blade = y - curve;
    float b = abs(blade);
    float contour = b + 1.12 * pow(abs(x), 1.45);
    float tips = .5 + .5 * cos(3.141593 * atlas.y);
    float breath = .76 + .12 * bass + .045 * sin(phase.y + tile.y * 3.141593);
    float3 night = float3(.008, .012, .030), jade = float3(.008, .54, .35), peacock = float3(.028, .12, .86);
    float3 brass = float3(1.48, .72, .12), cream = float3(1.38, 1.12, .65);
    float hue = .5 + .5 * sin(3.141593 * tile.y + 1.8 * octave + response.w * .8);
    float3 silk = lerp(jade, peacock, smoothstep(.20, .80, hue));
    float fill = 1 - smoothstep(breath - .032, breath + .032, contour);
    float quill = filament(blade, .032);
    // Intersect a family of cuts with the vane to engrave barbs; the two thread directions supply the underlying weave.
    float cut = (15 + 4 * controls.y) * (u - .37 * b + .10 * sin(4 * u)) + mid * .8;
    float groove = .5 + .5 * cos(cut * 3.14159);
    float warpThread = .5 + .5 * cos(87.964594 * atlas.x + 4 * sin(6.283185 * atlas.y));
    float weftThread = .5 + .5 * cos(50.265482 * atlas.y + 2 * sin(6.283185 * atlas.x));
    float thread = warpThread * weftThread;
    float3 backing = night + float3(.12, .02, .064) * (.35 + .65 * tips);
    backing += float3(.12, .11, .073) * thread * .56;
    float3 col = lerp(backing, silk * (.13 + .78 * groove) * (.77 + .23 * thread), fill);
    float outline = filament(contour - breath, .031);
    col += brass * (outline * (.59 + .45 * high) + quill * fill * .66);
    float2 eye = float2((x + .26) * 1.84, (blade - .06 * flip) * 2.54);
    float lid = length(eye);
    col = lerp(col, float3(.006, .016, .074), 1 - smoothstep(.63, .76, lid));
    col += cream * filament(lid - .70, .041) + jade * filament(lid - .48, .075) * 1.3;
    float glint = passingMark(frac(u + .25 * b), strikes[2], 1.34, .12);
    col += lerp(brass, cream, glint) * filament(length(eye - float2(-.13, .13)), .12) * (.55 + high * 2.8);
    col += brass * filament(breath - contour - .13, .017) * (.38 + 1.3 * glint);
    // Average the fabric inside each optical vanishing point when subpixel.
    float footprint = 2 * length(focus) / (sqrt(l2 * r2) * viewport.y * controls.x);
    col = lerp(col, float3(.074, .105, .12), smoothstep(.012, .10, footprint));
    return exposeGlass(col);
}
