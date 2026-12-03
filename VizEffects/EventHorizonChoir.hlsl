// @effect 1063 | Event Horizon Choir
// @mode direct
// @catalog 11 2 4
// @palettes Signature material | Chromatic complement | Pearl and ink
// @control 1 0 0 0 0.2 2 0.01 1 0 | Form scale
// @control 2 0 0 0 0.2 2 0.01 1 0 | Detail variation
// @control 3 0 0 0 0.2 2 0.01 1 0 | Radiance
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 0
// @profile 0 0 0 0 0 0 1048576 0
// @profile 0 0 0 0 0 0 1048576 0

// Event Horizon Choir
// A black lens bends a cloudy stellar sky through an accretion disk with opposing helical jets.
// Original analytic full-resolution composition with derivative-filtered contours and bounded procedural layers.
// Bass ejects knots into the jets, midrange drives infalling gas and treble races around the waveform photon ring.

#define A_STYLE 13
#include "ExpansionACommon.hlsli"
#include "TransientMarks.hlsli"
// Crisp photon rings, turbulent gold accretion and a strongly lensed upper arc.
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = APos(v.uv);
    float b = lowDrive(), m = midDrive(), h = highDrive();
    float2 q = rotate(p, .18 + .19 * sin(motion.y));
    float r = length(q), a = angleOf(q);
    // Displace the disk cross-section with the live waveform before measuring the projected ring.
    float diskWave = AWave(saturate(q.x * .28 + .5)) * (.018 + m * .085);
    float2 d = float2(q.x, q.y - diskWave) * float2(.75, 4.3 - b * .85);
    float disk = length(d), da = angleOf(d);
    float turbulence = noise(float2(cos(da), sin(da)) * 8 + disk * 6 - phase.y);
    float spiral = .5 + .5 * sin(da * 9 + disk * (95 + controls.y * 20) - phase.w * 2 + turbulence * 5);
    float infall = passingMark(saturate((1.45 - disk) * .82), strikes[1], 1.47, .11);
    float envelope = exp(-pow((disk - .79 - b * .14) / .31, 2));
    // Behind the lens the entire sky wraps onto a sheet of spiral dust.
    // Pairs of images bend in opposite directions across the Einstein radius.
    float2 sky = q * (1 - .29 / max(dot(q, q), .048));
    sky = rotate(sky, .37 * sin(phase.x * .44));
    float wisps = fbm(sky * 2.6 + float2(phase.y * .16, 0));
    float stream = sin(5.4 * sky.y + 2 * sky.x + 3.6 * wisps + 1.23 * sin(sky.x * 2.5 + phase.y * .31));
    float dust = exp(-abs(stream) * 4) * (.24 + .86 * wisps);
    float3 cloud = lerp(float3(.026, .034, .29), float3(.62, .055, .032), smoothstep(.36, .68, wisps));
    float magnetic = pow(.5 + .5 * cos(33 * wisps + sky.y * 8 + .33 * midDrive()), 4);
    float3 skyLight = cloud * dust * (.48 + magnetic * (.72 + 1.2 * m));
    skyLight += starField(sky, 28) * (.24 + .73 * h);
    float3 c = ASpace(p, .02) + skyLight +
               AHue(.12 + disk * .2) * envelope * (.045 + b * .12 + pow(spiral, 5) * (.35 + m * 2.1));
    float lens = length(float2(q.x, q.y + .13 + m * .065) * float2(1, 1.15));
    float lensed = exp(-pow((lens - .49) / .038, 2)) * smoothstep(-.01, .12, q.y);
    float knots = .5 + .5 * sin(a * 37 + phase.z + lens * 30);
    c += AHue(.26) * lensed * (.18 + knots * knots * (.7 + m));
    // Paired jets are seen above and below the lens. Plasma knots are born
    // on a kick and move out along a collimated helix while the core stays dark.
    float altitude = abs(q.y), jetDistance = max(0, altitude - .28);
    float path = sin(altitude * 13 - phase.y * 1.2 + sign(q.y)) * (.023 + .071 * altitude);
    float beam = abs(q.x - .16 * q.y - sign(q.y) * path);
    float jet =
        exp(-beam / (.015 + .071 * altitude)) * smoothstep(.24, .47, altitude) * exp(-jetDistance * 1.4);
    float knot = passingMark(jetDistance, strikes[0], 1.34, .095);
    float hotCore = exp(-beam / (.007 + .018 * altitude));
    c += jet * lerp(float3(.12, .13, .64), float3(.26, 1.1, 1.53), knot) *
         (.18 + 1.66 * b + 4 * knot + hotCore * (.26 + 1.45 * h));
    c *= smoothstep(.365, .385, r);
    float photon = r - (.39 + b * .018) - ARingWave(a / A_TAU + .5) * (.020 + .064 * m);
    c += float3(1, .64, .20) * AGlow(photon, .004) * (.8 + h * 1.4);
    c += AHue(.22) * AGlow(r - .411, .0015) * (.12 + m * .3);
    c += float3(.9, .25, .045) * exp(-abs(photon) * 35) * .10;
    // The approaching half of the disk is blue-white. Its opposite limb
    // falls into copper; the dark silhouette occludes the rear half.
    float side = smoothstep(-.57, .55, q.x);
    // Oscillating strands add differential rotation to the foreground disk crossing the shadow.
    float strands = .5 + .5 * cos(disk * 127 - da * 3 + 5 * turbulence - phase.z);
    float front = smoothstep(.365, .41, r) +
                  .86 * (1 - smoothstep(-.10, .04, q.y)) * (1 - smoothstep(.02, .14, abs(q.y)));
    float3 gas = lerp(float3(.93, .13, .014), float3(.36, .72, 1.25), side);
    c += gas * envelope * front * pow(strands, 3) * (.34 + 1.3 * m) * (.40 + side * .9);
    c += gas * exp(-abs(photon) * 15) * (.06 + .19 * b);
    c += envelope * front *
         (float3(.60, .81, 1.4) * pow(strands, 6) * h * 1.9 + gas * infall * (.5 + 1.8 * spiral));
    float bead = passingMark(frac(a / A_TAU + .5), strikes[2], 1.13, .11);
    c += float3(.78, .91, 1.6) * exp(-abs(photon) * 26) * bead * 1.4;
    return AOut(c);
}
