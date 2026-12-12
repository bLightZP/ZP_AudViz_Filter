// @effect 1125 | Koi Nocturne
// @mode direct
// @catalog 21 6 1
// @palettes Kohaku | Moonstone | Marigold
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Fish size
// @control 2 0 0 0 0.25 2 0.01 1 0 | Current
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// Two hand-patterned koi circle each other in moonlit water. Work backwards
// from the curved spine so the scales, markings and fins follow its motion.
// A kick sweeps the tails, vocals spread the fins and treble glints on scales.
#include "PrismStudio.hlsli"

// In local coordinates the head is on the left. Use a separate flowing
// reference curve for the tail fan so the lobes never detach from the body.
float3 carp(float2 p, float seed, float3 pigment, float3 water) {
    float t = phase.w + seed;
    float u = (p.x + .80) / 1.38;
    float tail = max(0, u - .83);
    float axis = .105 * cos(4.2*u + t*.45) + .13 * u * u * sin(5*u - t) * (1 + 1.32 * lowDrive());
    float y = p.y - axis, ay = abs(y);
    float w = .282 * sqrt(saturate(4*u*(1-u))) * (1.36 - u);
    float body = max(ay - w, max(-u, u - 1));
    float3 cream = float3(1.55,1.28,.94);
    float3 black = float3(.006,.009,.016);
    // The long translucent fins have a scalloped edge and comb-like rays.
    float fanAngle = atan2(ay, (u - .86) * 1.38);
    float fanSize = .46 * (.58 + .5 * sin(3.1 * fanAngle) + .026 * sin(fanAngle * 37));
    float fan = max(length(float2(tail * 1.38, y)) - fanSize, .89 - u);
    fan = max(fan, ay - .073 - tail * (1.03 + .64 * lowDrive()));
    float finU = (u - .23 - ay * .35) * 5.5;
    float fin = length(float2(finU, (ay - .236) / (.18 + .113 * midDrive()))) - 1;
    float ray = .5 + .5 * cos(lerp(finU * 19 + 6 * ay,fanAngle * 42,step(.8,u)));
    float finMask = ink(min(fan,fin));
    float3 col = water * (1 - .64 * exp(-max(0,body+.028)*13));
    col = lerp(col,lerp(cream,pigment,.34 + .19 * sin(12*u)) * (.27 + ray * .52),finMask * .85);
    // Staggered arcs read as scales. Pigment forms large islands independent
    // of the fine pattern and is clipped to the lit, rounded back.
    float2 cells = float2(u*21, y*17);
    cells.x += .5 * floor(cells.y);
    float seam = length(float2(frac(cells.x)-.15, frac(cells.y)-.5)) - .69;
    float scales = stroke(seam,.04) * smoothstep(.22,.38,u);
    float mask = silk(float2(u*6+seed,y*5)) + .2 * silk(float2(u*15,y*18));
    float3 skin = lerp(cream,pigment,smoothstep(.53,.59,mask));
    skin = lerp(skin,black,smoothstep(.81,.86,mask));
    float roundness = sqrt(saturate(1 - sq(y / max(.002,w))));
    skin *= (.24 + .81 * roundness) * (1 - .38 * scales);
    skin += cream * (scales * highDrive() + .34 * filament(y-.057,.032)) * roundness;
    float eye = length(float2(p.x + .60, ay - .137));
    skin = lerp(skin,black,ink(eye - .038));
    skin += float3(1.45,.72,.21) * stroke(eye-.034,.006);
    skin += 3 * ink(length(float2(p.x+.607,ay-.129)) - .008);
    skin *= 1-.42 * stroke(length(float2(p.x+.72,y))-.294,.004) * step(.09,ay);
    col = lerp(col,skin,ink(body));
    float barbel = ay - .073 - .021 * sin((p.x+.8)*27 + t);
    return col + cream * stroke(barbel,.003) * ink(abs(p.x+.795)-.09);
}
// A lily pad is a notched disk. Two offset whorls of petals sit above it,
// with a faint cast shadow that keeps the flowers separate from the fish.
float3 lily(float3 under, float2 p, float index) {
    float r = length(p), a = angleOf(p) + index + .22*sin(phase.y);
    float d = max(r - .93 - .023*cos(13*a), cos(a) - .96);
    float grooves = filament(sin(10*a + .66*r),.13);
    float3 leaf = float3(.016,.19,.104) * (.33 + .54*r + .47*grooves);
    float3 col = lerp(under * (1 - .36*exp(-max(d,0)*4)),leaf,ink(d));
    col += float3(.52,.84,.31) * stroke(d,.009) * .58;
    float2 flower = p - float2(.25,.18);
    float angle = angleOf(flower) + phase.x*.48;
    float rad = length(flower) / (.84 + .31*midDrive());
    [unroll] for (int k=0;k<2;++k) {
        float2 q = rad*dir((frac(angle*8/TAU + .5*k)-.5)*TAU/8);
        float petal = length((q-float2(.34,0)) * float2(1,2.5)) - .314;
        float3 pigment = lerp(float3(1.14,.053,.18),float3(1.8,1.24,.87),saturate(1.46*rad));
        col = lerp(col,pigment * (.64 + .36*cos(19*q.y)),ink(petal));
        rad *= 1.43;
    }
    return col + float3(1.5,.76,.12) * filament(rad,.26) * (1 + 2*highDrive());
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float t = phase.y;
    float3 red = tint(float3(1.56,.064,.008),float3(.025,.28,1.3),float3(1.6,.44,.01));
    float3 blue = tint(float3(.007,.105,.126),float3(.022,.032,.11),float3(.034,.11,.049));
    float3 gold = float3(1.8,.86,.24);
    // A drifting scalar field pinches caustics into slender intersecting lines.
    float pool = silk(p*2 + t*.31) + .35 * silk(6*p - t*.4);
    float2 ripple = p - float2(.8*cos(t),.43*sin(t));
    float r = length(ripple);
    float front = passingMark(r,strikes[0],1.7,.055);
    float2 q = p + controls.y * (.011 * dir(9*pool + t) + .016 * front * safeUnit(ripple));
    float3 col = blue * (.13 + (.79 + .41*midDrive()) * pool) + (.46 * blue + .058) * filament(sin(10*pool),.14);
    col += gold * .17 * filament(r, .33);
    // Compress the orbit when the fish turn across the short dimension.
    // Their fins can graze the border while both heads stay in view.
    float heading = .69 * phase.y + .14 * cos(t) + .053 * midDrive();
    float2 orbit = rotate(q / float2(min(1, viewport.z), 1), heading);
    float2 size = float2(.93 - .16 * sq(sin(heading)),.855) * controls.x;
    col = carp(rotate(orbit - float2(.146,.395), .22 * sin(t)) / size,2.1,red,col);
    col = carp(rotate(-orbit - float2(.16,.41), -.22 * cos(t)) / size,5.2,lerp(red,gold,.48),col);
    col += (blue + .18) * (.17 + .93 * midDrive()) * filament(sin(10*pool + 2*midDrive()),.086);
    col += gold * (.047 + .25 * highDrive()) * filament(sin(46*r - t),.18) * (.25 + front);
    col += gold * (.36 + 1.8 * highDrive()) * motes(q*7 + t*.16,1.45);
    float2 pad = float2(.84 * viewport.z, .54);
    col = lily(col,(p-pad+.044*dir(t))/.325,.3);
    col = lily(col,(p+pad+.064*dir(-t))/.375,3.1);
    return develop(col);
}
