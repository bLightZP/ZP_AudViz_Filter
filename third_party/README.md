# Dependency provenance

The filter’s license is available in the [repository root](../LICENSE). The imported components below retain their respective licenses.

## Microsoft DirectShow BaseClasses

- Source: https://github.com/microsoft/Windows-classic-samples/tree/434f6002bdf9cf9829406c3ff2b33387982d6168/Samples/Win7Samples/multimedia/directshow/baseclasses
- Pinned repository revision: `434f6002bdf9cf9829406c3ff2b33387982d6168`.
- License: upstream MIT license, retained in `directshow_baseclasses/LICENSE`.
- Import: the eight `.cpp` files listed by CMake, plus the header closure of `streams.h`. No registration implementation, legacy effect/plugin host, third-party shader, font, artwork, FFT, or codec is imported.
- `upstream-sha256.json` records the original downloaded bytes before local modifications. It intentionally describes upstream files, not the modified files below.
- File review: imported headers/sources carry Microsoft copyright notices. The repository license mentions SIL-licensed portions elsewhere; no fonts or other SIL assets are included here. Preserve the complete upstream license and file notices when distributing binaries.

Local changes:

1. `videoctl.h`: remove redundant in-class qualification from `CAggDirectDraw`'s destructor so modern conforming MSVC can parse the otherwise unused declaration.
2. `wxdebug.cpp`: disable profile/registry-based logging setup in `DbgInitialise`; retain debug object accounting without reading/writing machine-wide logging configuration or honoring break-on-load settings. Debug tracking is terminated on DLL detach after objects/workers have been released.

3. `wxdebug.cpp`: route assertion/break diagnostics to `OutputDebugString`, always choose the continue result, and break only when a debugger is attached. The imported debug code creates no modal dialog. This does not turn a failed invariant into a recovery strategy; runtime faults are handled explicitly in project code.
4. `amfilter.cpp`: test `m_bCanReconnectWhenActive` before the stopped-state check in connection guards. Active-capable pins avoid an unsynchronized raw owner-state read; project pin wrappers serialize connection mutations and drain sessions before detach.

BaseClasses are compiled with their original Windows `min`/`max` macros; project code uses `NOMINMAX`. No upstream code is downloaded during configure, build, test, or runtime.

## Other build and runtime components

MSVC, CMake, Ninja, the Windows SDK, and `fxc.exe` are development tools from the local Visual Studio installation. HLSL is compiled and embedded at build time. `/MT` (Release) and `/MTd` (Debug) link the MSVC CRT statically; distribute Release binaries only under the applicable Visual Studio redistribution terms. Windows DirectShow, COM, D3D11, and DXGI are OS dependencies. No developer shader compiler or separate VC++ redistributable is needed at runtime.

Installed LAV, madVR, MPC-VR, and the MP3 files are used only by local tests and are not vendored or packaged.


## Original DSP and SDK identifier selection

PCM/float conversion, resampling, radix-2 FFT, feature extraction, synthetic features, and history/queue code under `src/analysis` are original project implementations. No third-party FFT or DSP source was imported. Numerical reference tests use a direct DFT and analytic signal expectations.

The installed SDK's `strmiids.lib` and `uuid.lib` export different values under the same `IID_IQualityControl` symbol. DirectShow requires `{56A868A5-0AD4-11CE-B03A-0020AF0BA770}` from `strmiids.lib`; `uuid.lib` supplies `{6BC096AB-0CE6-11D1-BAAE-00C04FC2E20D}`. The shared `dshow_guids` CMake dependency keeps `strmiids` first, and native targets use full linking so stale incremental selections do not survive a changed library order. The `quality` test checks the SDK identifier, typed/explicit queries, and pin identity. No SDK file was modified.

## Visualization sources

Liquid Chrome includes work from Audiofilus under the MIT license. Its notice is included in the filter resources and in the editable shader. [Audiofilus license](audiofilus/Audiofilus-LICENSE.txt) · [Liquid Chrome source](../VizEffects/LiquidChrome.hlsl)

The optional projectM plugin includes separate dependency archives, notices and preset licenses. [Plugin distribution details](../plugins/projectM/README.md)
