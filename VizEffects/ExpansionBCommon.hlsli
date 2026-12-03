#include "NativeCommon.hlsli"
// Original analytic optics for the kinetic and architectural collection.
// All sources, edge coverage and highlights are evaluated at output resolution.
static const float BPI = 3.14159265359;
#ifndef B_THEME
#define B_THEME 0
#endif
float2 bScreen(float2 uv) {
    return (uv - .5) * float2(viewport.z, -1) * 2 / max(.35, controls.x);
}
float bWave(float u) {
    return dot(waveform(saturate(u)), float2(.5, .5));
}
float3 bHue(float t) {
    // Deliberate two-material harmonies, with a slow musical crossfade. Avoid
    // putting an entire rainbow onto every object and washing its shadows grey.
    float3 a, b;
    if (B_THEME == 0) {
        a = float3(.008, .68, .82);
        b = float3(1.7, .32, .018);
    } else if (B_THEME == 1) {
        a = float3(1.3, .56, .10);
        b = float3(.10, .28, .43);
    } else if (B_THEME == 2) {
        a = float3(.018, .64, .48);
        b = float3(1.3, .018, .20);
    } else if (B_THEME == 3) {
        a = float3(.20, .035, 1.2);
        b = float3(.02, .85, 1.1);
    } else if (B_THEME == 4) {
        a = float3(1.35, .20, .055);
        b = float3(.008, .47, .53);
    } else if (B_THEME == 5) {
        a = float3(.025, .17, 1.25);
        b = float3(.85, .045, .54);
    } else if (B_THEME == 6) {
        a = float3(1.6, .11, .018);
        b = float3(1.3, .72, .04);
    } else {
        a = float3(.45, .03, 1.2);
        b = float3(.008, .65, .36);
    }
    if (controls.w > 1.5) {
        a = a.brg;
        b = b.gbr;
    } else if (controls.w > .5) {
        a = a.gbr;
        b = b.brg;
    }
    float u = .5 + .5 * sin(6.2831853 * t * (.65 + controls.y * .35) + response.w * .13);
    return lerp(a, b, smoothstep(.28, .72, u));
}
float3 bBackground(float2 p) {
    float halo = 1 / (1 + dot(p, p) * 1.4);
    return float3(.0003, .0008, .0025) + bHue(.6) * halo * .007;
}
float bFill(float d) {
    return saturate(.5 - d / max(fwidth(d), .00025));
}
float bLine(float d, float width) {
    return bFill(abs(d) - width);
}
float bGlow(float d, float width) {
    d = abs(d);
    width = max(width, .0004);
    float q = d / width;
    return bLine(d, width * .25) * .8 + .42 / (1 + q * q) + .055 / (1 + q * q * .045);
}
float bBox(float2 p, float2 size) {
    float2 q = abs(p) - size;
    return length(max(q, 0)) + min(max(q.x, q.y), 0);
}
float bSegment(float2 p, float2 a, float2 b) {
    float2 ab = b - a;
    return length(p - a - ab * saturate(dot(p - a, ab) / max(dot(ab, ab), 1e-6)));
}
float bEllipse(float2 p, float2 radii) {
    return (length(p / max(radii, .001)) - 1) * min(radii.x, radii.y);
}
float bPolygon(float2 p, float sides, float radius) {
    float a = angleOf(p), sector = 6.2831853 / sides;
    return length(p) * cos(floor(.5 + a / sector) * sector - a) - radius;
}
float3 bMetal(float3 hue, float2 n, float grain) {
    float z = sqrt(saturate(1 - dot(n, n)));
    float diffuse = saturate(dot(float3(n, z), safeUnit(float3(-.5, .7, 1.2))));
    float highlight = saturate(dot(float3(n, z), safeUnit(float3(.25, .55, 1))));
    float shine = pow(highlight, 80) * 2.2 + pow(highlight, 12) * .12;
    float strip = pow(saturate(1 - abs(n.x * .7 + n.y * .9 - .12) * 7), 12) * .4;
    float rim = pow(1 - z, 3);
    return hue * (.035 + diffuse * .65) + float3(.8, .92, 1) * (shine + strip) * (.8 + highDrive()) +
           hue * rim * .18 + grain * .015;
}
float4 bFinish(float3 c) {
    c = max(0, c * controls.z);
    return float4(sqrt(c / (1 + c)), 1);
}
