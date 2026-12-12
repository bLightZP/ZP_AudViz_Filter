// @effect 1124 | Midnight Express
// @mode direct
// @catalog 20 5 1
// @palettes Shinjuku | Kowloon | Hologram
// @control 1 0 0 0 0.65 1.4 0.01 1 0 | Lens length
// @control 2 0 0 0 0.25 2 0.01 1 0 | Rainfall
// @control 3 0 0 0 0.3 2 0.01 1 0 | Exposure
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536
// @profile 0 0 0 0 0 0 1048576 65536

// Drive into a canyon of neon signs on a rain-soaked night. At the horizon
// alternating towers respond to individual bands. The two lane strobes chase
// the bass, vocals switch on whole banks of windows, hi-hats catch the rain.
#include "PrismStudio.hlsli"

float3 city(float2 p, float3 pink, float3 ice) {
    float t = phase.w;
    float side = sign(p.x), x = abs(p.x);
    float3 color = lerp(.18 * pink, .025 * ice, smoothstep(.06, .75, p.y));
    float haze = exp(-5.7 * length(p));
    color += (ice + .15) * haze * 1.75;
    // Logarithmic street coordinates make each facade grow continuously as
    // it approaches the viewer. Building IDs stay attached to the street.
    [unroll] for (int i = 0; i < 4; ++i) {
        float f = float(i);
        float u = log2(max(x, .025)) * (2.6 - .22*f) - .42*t + f*.63;
        float k = floor(u), s = frac(u);
        float unit = max(.015, x * exp2(-s / (2.6 - .22*f))) * (.55 - .059*f);
        float id = dust(float2(k + i * 14, side));
        float3 neon = lerp(ice, pink, step(.55,id));
        float height = unit * (1.7 + 3.1 * id + 1.4 * spectrumShape(id));
        float y = p.y - .078 * x;
        float mask = ink(max(y-height,-y)) * smoothstep(.04,.097,x);
        float2 wall = float2(s, y / unit);
        float2 panels = wall * float2(6,13);
        float2 offset = abs(frac(panels) - .5);
        float panes = ink(max(offset.x-.31,offset.y-.21));
        float lit = smoothstep(.51,.74,dust(floor(panels) + id*120) + midDrive() * .32);
        float3 facade = (.004 + .013 * id) * ice + neon * panes * lit * (.12 + .44 * id);
        facade *= .27 + .73 * step(.19,s);
        facade += neon * (filament(s-.19,.018) + filament((height-y)/unit,.013)) * (1.1 + highDrive());
        // Vertical light boxes carry segmented abstract neon characters.
        float2 tile = float2((s-.68)*2.4, (wall.y-.28)*2);
        float box = max(abs(tile.x)-.41,abs(tile.y-1.85)-1.85);
        float2 glyph = float2(tile.x,frac(tile.y)-.5);
        float zig = .21 * sign(sin(8 * id + floor(tile.y)));
        float neonStroke = min(abs(abs(glyph.y) - .23),abs(glyph.x + zig * glyph.y - .075));
        neonStroke = min(neonStroke, abs(glyph.y + zig + .6 * glyph.x));
        float glyphMask = ink(max(abs(glyph.x)-.265, abs(glyph.y)-.343));
        float3 signColor = neon * (.23 + 2 * filament(box,.042)) +
                           (neon + .4) * glyphMask * stroke(neonStroke,.033) * (1.6 + 4 * midDrive());
        facade += (ink(box) * signColor + .19 * neon * filament(box,.17)) * step(.33,id);
        color = lerp(color,facade + ice * haze * .32,mask);
    }
    return color;
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = (plane(v.uv) + float2(0,.105)) / controls.x;
    p.x -= .13 * sin(phase.y) * (.9 - p.y);
    float3 ice = tint(float3(.015,.61,1.6),float3(.01,.95,.64),float3(.34,.1,1.5));
    float3 hot = tint(float3(1.65,.018,.26),float3(1.85,.24,.015),float3(.08,1.2,1.4));
    hot = lerp(hot, hot.rbg, .18 + .18 * sin(response.w));
    // Reflect above the curb. Use a highly anisotropic height field on the asphalt.
    float wet = .078 * abs(p.x) - p.y;
    float rough = silk(p * float2(42,277)) - .5;
    float reflection = max(0,wet) * (1 + controls.y * rough * .57);
    float2 reflected = p + float2(.085 * reflection * rough, 2 * reflection);
    float3 col = city(reflected,hot,ice);
    col *= lerp(1, .27 + .22 * rough, smoothstep(0,.012,wet));
    float y = max(.008,-p.y);
    float lane = abs(p.x) / y;
    float depth = 1 / y + 2.7 * phase.w;
    float3 light = p.x > 0 ? ice : hot;
    float dash = smoothstep(.24,.29,frac(depth * .36)) * smoothstep(.025,.12,y);
    float pulse = passingMark(y, strikes[0], 2.1, .14);
    float trails = filament(lane-1.82,.04) + .31 * filament(lane-1.82,.24) + .63 * filament(lane-2.11,.014);
    col += (light * (trails * (1 + pulse * 4 + lowDrive()) + .35 * filament(lane-3.47,.15))
         + float3(1,.7,.37) * dash * filament(lane-.78,.019)) * smoothstep(.01,.07,y);
    col += .07 * light * exp(-y * 6) * filament(p.y, .048);
    float2 rain = float2(p.x * 81 + p.y * 14, p.y * 7 + phase.w * 6);
    float streak = filament(frac(rain.x) - .5,.047) * sq(sin(PI * frac(rain.y)));
    col += (.13 + highDrive()) * controls.y * streak * step(.79,dust(floor(rain))) * (ice + .32);
    return develop(col);
}
