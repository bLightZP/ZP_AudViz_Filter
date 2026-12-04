# Creating effects

Save a UTF-8 .hlsl file with a unique numeric ID and a display name. Choose **Properties â†’ Manage effects â†’ Add file** to import it. The manager copies the script and the .hlsli files its preprocessor uses into a private folder under `%ProgramData%\ZP AudViz Effects`. Place custom helpers beside the source script. The manager also resolves supplied helpers from the installed VizEffects folder. Both filter architectures use the same library. To update an import, remove it and add the edited original again.

## A working first effect

Save this as `TidalWire.hlsl`. The line follows the stereo waveform. A kick widens its halo, and high frequencies turn its core white. Change the width, palette and waveform mix to see how each affects the result.

```hlsl
// @effect 20001 | Tidal Wire
#include "NativeCommon.hlsli"

float4 ps_main(Vertex v) : SV_TARGET {
    float2 p = (v.uv - 0.5) * float2(viewport.z, 1);
    float2 lr = waveform(v.uv.x);
    float center = 0.12 * sin(6 * p.x + phase.x)
                 + 0.16 * (lr.x + lr.y) * controls.x;
    float d = abs(p.y - center);
    float core = 1 - smoothstep(0.002, 0.002 + max(fwidth(d), 0.0001), d);
    float glow = exp(-d * 32 / (1 + 3 * lowDrive()));
    float3 ink = theme(0.5 + 0.5 * sin(response.w + p.x * controls.y));
    return float4(finish(controls.z * (ink * glow + core * (0.3 + highDrive()))), 1);
}
```

The shared header supplies `vs_main`, a fullscreen triangle, and the `Vertex` type. Pixel shaders use Shader Model 5 HLSL. UV runs from (0, 0) at the top left to (1, 1) at the bottom right. Return display RGB in 0–1 and alpha 1 from `ps_main`. The supplied `finish` helper maps linear light to display values.

## Passes

| Header directive | Entry points and inputs |
| --- | --- |
| `// @mode direct` (default) | `ps_main` draws at output resolution. Aurora Cathedral is an example. |
| `// @mode feedback` | `update_ps` reads the previous RGBA16F image from `firstImage` and writes the next. `ps_main` reads that result at output resolution. History starts black. Liquid Chrome uses this for trails. |
| `// @mode grid` | `seed_ps` initializes state on reset. `update_ps` advances it in 1/60 s steps, capped per frame. `ps_main` displays the latest state. Datamosh Garden combines stored ink with freshly drawn edges. |

All pixel entries have the same signature. Sample history with `firstImage.SampleLevel(linearClamp, uv, 0)`. In feedback mode use `viewport.w` for elapsed seconds and exponential decay such as `exp(-rate * viewport.w)`. In grid mode use `timing.x` for the fixed step. A seek or fresh selection resets history. Keep bright edges in the final pass so they stay sharp when the history grid is smaller than the display.

## Audio and frame inputs

| Input | Meaning |
| --- | --- |
| `waveform(u)`, `band(u)` | Interpolate 128 signed stereo waveform samples or 32 conditioned spectrum bands. Use a coordinate from 0 to 1, with bass at the low end of the spectrum. |
| `levels.xyzw`, `accents.xyzw` | Bass, midrange, treble and overall body. Accents give fast low/mid/high attacks and spectral centroid. `lowDrive()`, `midDrive()`, `highDrive()` combine level and attack. |
| `strikes[0..2]` | Bass, mid and high events. Each vector contains the latest age in seconds and strength in `xy`, and the preceding pair in `zw`. `TransientMarks.hlsli` provides `passingMark` for travelling pulses. |
| `response.xyzw`, `phase`, `motion.xy` | Energy, punch, rhythmic drive and integrated color phase. The four animation phases and two slower motion phases advance continuously with the music. |
| `stereo.xyzw` | Left and right RMS, stereo spread and peak. |
| `viewport.xyzw`, `grid.xyzw` | Output width, height, aspect and frame delta in seconds. Grid width, height and inverse dimensions. |
| `timing.yzw`, `historyInfo.xy` | Gated pulse, its age and normalized seed. Feedback mode also supplies a smoothly changing pair of light-direction coordinates in `historyInfo.xy`. |

## Optional metadata

Place directives in consecutive `// @` lines at the top of the file. The only required line is `// @effect ID | Name`. Choose an unused positive ID from 2 to 2147483647 and keep it across edits so saved selections survive. New custom scripts can start at 20000. The first accepted script owns its ID.

- `@palettes Name A | Name B | Name C` names three choices. Read `controls.w` (0–2) when choosing colors, or use `theme(t)`.
- `@control ID TYPE FLAGS UNIT MIN MAX STEP DEFAULT ENUMCOUNT | Name` declares one control. Supply all four in `controls.xyzw` order or omit all four. Defaults are Scale, Detail and Emission (0.25–2, initially 1), followed by Palette. Example: `// @control 1 0 0 0 0.25 2 0.01 1 0 | Scale`. Type 0 is float, 1 is integer. Flag 1 rebuilds state on change. Use unit 0 for effect-specific values and enum count 0 for numeric controls. Control IDs must be distinct. The fourth control is integer 0–2 with step 1 and enum count 3.
- `@profile WIDTH HEIGHT RAYSTEPS ITERATIONS PARTICLES SUBSTEPS GPUBYTES CPUBYTES` supplies Low, Balanced and High profiles, in that order. Supply three lines or use the defaults (640×360, 1280×720 and 2560×1440 history bounds). Bounds preserve aspect ratio. A 0×0 bound uses output size. `limits.xyzw` exposes the four work counts. Only grid substeps are scheduled by the filter (1–4 per frame). The shader chooses how to use the other counts. GPU and CPU budgets are capped at 128 MiB and 16 MiB respectively. Two history surfaces need approximately 16 bytes per grid pixel together.
- `@catalog ORDER FAMILY REVISION` controls initial ordering, family (1–8) and effect revision (default 1). Existing catalog indices stay stable when more scripts are discovered during playback.
- `@travel tunnel` makes `motion.z` a repeating 64-unit travel coordinate. The third control sets speed and bass attacks briefly reverse travel. See Phasegate Tunnel.

## Testing and diagnostics

Use quoted `.hlsli` filenames from the same folder for shared code. Each source file can be up to 1 MiB. Compare a quiet passage with a percussive one and check landscape and portrait output. At 3840×2160 the entire frame has 33.3 ms at 30 fps or 16.7 ms at 60 fps. Measure on the target GPU. Limit per-pixel loops, use `fwidth` on fine patterns and put expensive recurring detail into a smaller feedback grid.

Compilation runs in the background. Selecting a queued script moves it ahead of other waiting scripts and displays **Compiling . . .** until it can draw. Both architectures reuse bytecode from `%LOCALAPPDATA%\Inmatrix\ZPAudViz\ShaderCache`. Changing shader code or an included helper invalidates the affected cache entry when the filter reloads. A failed script leaves playback running. Look for `<filename>.hlsl.log` in the cache folder for metadata or compiler errors.
