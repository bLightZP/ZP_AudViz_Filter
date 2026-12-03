// @effect 1119 | Basalt Choir
// @mode direct
// @catalog 3 8 1
// @palettes Ivory and carmine | Amethyst | Copper patina
// @control 1 0 0 0 0.7 1.4 0.01 1 0 | Scale
// @control 2 0 0 0 0.25 2 0.01 0.95 0 | Column relief
// @control 3 0 0 0 0.5 1.8 0.01 1 0 | Emission
// @control 4 1 0 0 0 2 1 0 3 | Palette
// @profile 0 0 40 12 0 0 134217728 1048576
// @profile 0 0 56 16 0 0 134217728 1048576
// @profile 0 0 72 20 0 0 134217728 1048576

// Basalt Choir
// An oblique tracking shot passes over interlocking ceramic organ stops. The raised columns occlude one another and reveal recessed windows.
// Native-resolution analytic composition.
// Individual spectrum bins raise columns, midrange lights windows, and treble picks out brass rivets.

#include "OpticalHistory.hlsli"

// Cross cell boundaries front to back. The capped slope and four-unit
// vertical span bound traversal to at most twenty horizontal crossings.
float cellNote(float2 id) {
    return frac(dot(id, float2(.173, .317)) + .01);
}
float pillarHeight(float2 id) {
    float note = cellNote(id), voice = band(note);
    float phrase = .5 + .5 * sin(dot(id, float2(.68, .91)) + phase.z * .60);
    return .18 + 1.30 * phrase * phrase + .51 * hash(id + 1) + voice * (.79 + .26 * controls.y) +
           lowDrive() * (.07 + .45 * (1 - note));
}
float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = opticalPlane(v.uv);
    float heading = .77 + .30 * sin(phase.y * .38);
    float2 across = float2(cos(heading), sin(heading)), away = float2(-across.y, across.x);
    float lean = .68 + .16 * sin(phase.x * .54);
    float2 drift =
        clamp((away * (lean + p.y * .60) + across * p.x * .59) / max(.40, 1 - .26 * p.y), -2.5, 2.5);
    float2 origin = float2(phase.z * .58, phase.y * .57) + drift * 3.72;
    float2 cell = floor(origin), stepXY = sign(drift);
    // Measure the ray distance to the next grid edge on each axis. Visit cells in order so nearer pillars hide farther ones.
    float2 dt = 1 / max(abs(drift), .0001);
    float2 next = abs((cell + step(0, drift) - origin) * dt);
    float entry = 0, depth = 0, height = 0;
    float2 wall = 0;
    bool roof = true;
    [loop] for (int i = 0; i < 23; ++i) {
        height = pillarHeight(cell);
        float top = 4.0 - height;
        if (top <= min(next.x, next.y)) {
            roof = top >= entry;
            depth = max(entry, top);
            break;
        }
        bool crossX = next.x < next.y;
        entry = crossX ? next.x : next.y;
        wall = crossX ? float2(-stepXY.x, 0) : float2(0, -stepXY.y);
        if (crossX) {
            cell.x += stepXY.x;
            next.x += dt.x;
        } else {
            cell.y += stepXY.y;
            next.y += dt.y;
        }
    }
    float2 local = saturate(origin + drift * depth - cell);
    float z = 4.0 - depth, note = cellNote(cell), h = highDrive(), mid = midDrive(), bass = lowDrive();
    float paint = frac(note * 4 + .18 * sin(response.w));
    float3 base = lerp(float3(.15, .14, .14), float3(1.14, .99, .73), smoothstep(.08, .91, paint));
    if (note > .57)
        base = lerp(float3(.20, .002, .015), float3(1.37, .027, .014), paint);
    if (note < .19)
        base = float3(.009, .023, .048);
    float3 brass = float3(1.48, .83, .25);
    float3 col;
    if (roof) {
        float2 center = 2 * local - 1;
        // Use face-local coordinates to engrave the top dial; side faces use vertical slots instead.
        float square = max(abs(center.x), abs(center.y));
        float stepFace = smoothstep(.74, .79, square);
        col = base * (.43 + .59 * local.y + .34 * stepFace);
        col += brass * filament(square - .88, .023) * (.34 + h);
        float2 dial = rotate(center, phase.x + 6.28 * note);
        float design = hash(cell + 6);
        if (design > .69)
            dial = abs(dial) - .30;
        float radius = length(dial);
        float target = .31 + .16 * band(note) + bass * .095;
        float bore = 1 - smoothstep(target - .075, target, radius);
        col = lerp(col, float3(.008, .010, .017) + base * max(0, dial.y) * .42, bore);
        col += lerp(base * 2, brass, .55) * filament(radius - target, .035) * (.64 + .6 * mid);
        float registerPlate = (1 - smoothstep(.50, .64, abs(center.y))) * smoothstep(.03, .33, abs(center.x));
        float grille = filament(sin(center.y * 24), .20);
        if (design < .27)
            col = lerp(col, base * .26 + brass * grille * (.45 + mid), registerPlate);
        col *= 1 - .60 * smoothstep(.44, .49, radius) * (1 - smoothstep(.59, .65, radius));
        col += float3(.53, 1.0, 1.23) * filament(dial.x, .032) * step(0, dial.y) * step(dial.y, target);
        float rivet = length(abs(center) - float2(.70, .70));
        col += brass * filament(rivet, .043) * (.48 + 2 * h);
    } else {
        float along = abs(wall.x) > .5 ? local.y : local.x;
        float bevel = min(along, 1 - along);
        float key = .26 + .30 * abs(wall.y);
        float stories = z * (4.4 + .7 * controls.y);
        float slots = frac(along * 5);
        float lamps = smoothstep(.15, .24, slots) * (1 - smoothstep(.71, .80, slots));
        lamps *= smoothstep(.14, .24, frac(stories)) * (1 - smoothstep(.63, .80, frac(stories)));
        float lit =
            smoothstep(.19, .26, band(note) + .32 * mid + .25 * sin(stories - frac(stories) + note * 31));
        col = base * key * (.42 + .58 * z / max(.15, height));
        col += lerp(float3(.19, .44, .46), brass, paint) * lamps * (.13 + lit * 1.4);
        col += brass * filament(bevel, .013) * (.29 + .70 * h) + base * filament(z - height + .07, .039);
    }
    return exposeGlass(col);
}
