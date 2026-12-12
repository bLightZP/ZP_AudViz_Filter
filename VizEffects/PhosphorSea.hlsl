// @effect 1131 | Phosphor Sea
// @mode feedback
// @catalog 27 5 1
// @palettes Luminous tides | Lava | Wisteria
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Wave height
// @control 2 0 0 0 0.25 2 0.01 1 0 | Persistence
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 640 360 0 0 0 1 67108864 65536
// @profile 1152 648 0 0 0 1 67108864 65536
// @profile 1920 1080 0 0 0 1 67108864 65536

// A breaking wave made of thousands of individually lit phosphor beads.
// Project a bank of staggered rows, then solve the nearest bead along each
// row in screen space. No mesh, sorting buffer or per-particle draw calls.
// The spectrum lifts columns, the waveform rides the crest and percussion
// rolls a brighter front from the back of the ocean to the camera.
#include "PrismStudio.hlsli"

float3 surf(float2 p, bool history) {
    float3 color = 0;
    float t = phase.z;
    float kick = lowDrive(), mids = midDrive(), air = highDrive();
    float3 deep = tint(float3(.022,.073,1.14),float3(.36,.004,.19),float3(.14,.008,.62));
    float3 peak = tint(float3(.014,1.14,.82),float3(1.74,.14,.009),float3(.39,.36,1.62));
    float3 foam = tint(float3(1.33,.67,.084),float3(1.52,1.14,.36),float3(1.38,.19,.57));
    float2 q = rotate(p,.17*sin(phase.y));
    float carrier = sin(q.x*1.84 + t);
    float sampleAt = saturate(.47 + .27*q.x);
    float signal = prismWave(sampleAt);
    float bandsAtX = spectrumShape(sampleAt);
    [loop] for (int i=0; i<36; ++i) {
        // Wrap only at the two faded edges of the field.
        float z = frac(i/36.0 + phase.w*.046);
        float depth = z*z;
        float spacing = .014 + .048 * depth;
        float cell = q.x / spacing + 7.0*z;
        float dx = (frac(cell)-.5) * spacing;
        // Snap the height sample to the same center as the projected bead.
        // This keeps dots round even on a steep crest.
        float x = q.x - dx;
        float wave1 = cos(2.69*x + 6.7*z + t) + .54*sin(4.12*x - 8.6*z + phase.y);
        float wave2 = sin(1.8*x + 14.1*z - t*1.3);
        float pressure = passingMark(z,strikes[0],1.35,.073);
        float crest = exp(-sq((z-.52)*8));
        float height = .48 - 1.32*depth + .26*carrier;
        height += controls.x * (.255*wave1 + .13*wave2 + .16 * pressure + .19*kick * wave1);
        height += (.19 + .38*mids) * crest * (signal*.73 + bandsAtX);
        float d = q.y - height;
        float size = spacing * (.129 + .058 * air + .047 * crest);
        // Integrate the subpixel footprint in the distance. Keep soft haloes
        // in history, while the final pass restores pin-sharp bead centers.
        float pixel = history ? grid.w : 1 / viewport.y;
        float width = max(size, pixel);
        float bead = exp2(-(dx*dx + d*d) / sq(width)) * size/width;
        float glow = exp2(-sq(d / (size*3.7)));
        float3 dye = lerp(deep,peak,.5+.5*sin(6*z + x*1.4 + response.w));
        dye = lerp(dye,foam,saturate(.76*crest + .51*pressure + .19*wave1));
        float shine = .29 + bandsAtX + .79*air + 1.9*pressure;
        float fade = smoothstep(0,.09,min(z,1-z));
        color += (dye + .19 * air) * (bead * 2.7 + .037 * glow) * fade * shine;
    }
    return color;
}
float4 update_ps(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float2 drift = float2(p.x * .083,-.17 + .12*sin(p.x*3+phase.z));
    return float4(advectedLight(v.uv,drift * controls.x,surf(p,true),5.4,6),1);
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = plane(v.uv);
    float3 color = surf(p,false) + .40 * readLight(v.uv);
    color += float3(.002,.006,.024) * (1.3 - .6 * p.y);
    return develop(color);
}
