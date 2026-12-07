# Native effect control prototype

The C++ contract is `include/ZPAudVizEffects.h`; Delphi uses `interop/delphi/ZPAudVizEffects.pas`. Query the filter's canonical COM identity for IID `{7A27654D-1614-454B-8083-1FD263264834}`. This is a separate prototype interface; never reinterpret v1 reserved fields or append methods to `IZPAudVizControl`. Both interfaces preserve normal IUnknown ownership. No DLL registration is needed for the standalone factory examples.

## Records and strings

Use 8-byte packing and exact `size`/`version = 1`; zero all reserved fields. Sizes, identical in x86/x64, are catalog 32, effect 48, parameter 48, palette 32, selection 48, value 16, batch 32 and status 96 bytes. Selection seed is at offset 32, status requested serial at 48 and applied time at 80. The legacy Delphi units and the standalone Delphi 7 Win32 binding represent unsigned 64-bit values with bit-preserving `Int64`; the standalone Delphi 10.3 Win64 binding uses `UInt64`. Use `ZP_EFFECT_ANY_REVISION` for an unconditional selection (`-1` in the Delphi 7 binding). The [standalone binding guide](../interop/delphi/README.md) describes both targets.

All names use caller-owned UTF-16 buffers. Capacity and required length count characters including the NUL terminator. A null buffer with capacity zero queries length, returns `HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)` and writes required length only. Metadata and existing caller bytes remain unchanged on an insufficient buffer. Parameter value capacities count records, not bytes; a short value buffer similarly leaves revision/data unchanged. No filter-owned string pointers escape the call.

`GetCatalog` counts available implementations, including ribbon. Enumerate `GetEffect` by zero-based index; persist the returned stable ID and effect revision, never the index. `GetParameter`/`GetPalette` take an available effect ID and zero-based index. Parameter units are currently normalized/effect-specific (`unit = 0`); limits and steps are metadata. A step describes UI granularity; float values anywhere within the inclusive range are valid. Integer controls require exact integers. Palette IDs are zero-based and map to the reported integer parameter.

## Requests and revisions

`SelectEffect` takes ID, quality 0/1/2 (Low/Balanced/High), fade 0–3000 ms, seed policy and expected revision. The default quality is Balanced. The duration field is retained for compatibility. Every valid duration selects a direct cut once preparation completes. Seed policy 0 resolves the v1 configuration seed, 1 retains the previously requested seed policy, and 2 uses an explicit 64-bit seed. Selection restores that effect's defaults and requests fresh history. Expected revision may be `ZP_EFFECT_ANY_REVISION` for an unconditional selection, otherwise it must equal the requested revision. Stopped requests are accepted without creating GPU resources.

`GetParameters` returns the requested target values and current request revision for the requested effect. Submit `SetParameters` with that effect ID and exact revision. Validation is atomic: unknown/duplicate IDs, nonfinite/out-of-range/noninteger values, reserved bits and stale revisions reject the entire batch. Structural controls request a history reset; continuous controls smooth on the GPU worker (120 ms response). `ResetDefaults` also requires exact ID/revision and resets history. CPU ribbon controls currently apply at a frame boundary without GPU smoothing.

Successful mutators return `ZP_S_OPERATION_PENDING` (`0x00040202`) and a monotonically increasing serial. An accepted selection also writes its stable ID to the current user’s preferences. GPU preparation runs on the render worker. Latest request wins, including coalesced parameter updates. Request serials are per filter instance, not audio generations or catalog revisions.

Unknown or planned IDs return `ZP_E_EFFECT_NOT_AVAILABLE` (`0x80040221`); stale updates return `ZP_E_EFFECT_STALE` (`0x8007051A`). Invalid input returns `E_INVALIDARG`/`E_POINTER`. Errors leave requested state intact. Read-only calls do not consume serials. Mutating calls made reentrantly from downstream delivery are rejected consistently with the existing control interface.

## Status and completion

`requestedId` and `requestedQuality` describe the desired state; `activeId` and `effectiveQuality` describe the actual render path. `pendingId` and the pending flag include fresh-session preparation even if an earlier session completed the same serial. `completedSerial` is the latest processed serial (including a failed preparation), not evidence that every intermediate request rendered. `revision` equals the requested serial for parameter compare-and-set operations. `seed` reports the resolved requested seed.

`lastResult` reports the effect preparation result while on the GPU path, or the visualization failure reason while using CPU recovery. On preparation failure the old healthy effect remains active, completion advances, and a new request can retry. A preparation error does not replace a healthy v1 video transport HRESULT. CPU fallback reports actual ribbon ID 1, effective Low quality and the fallback flag while retaining the requested ID. Stopped status reports active ID zero/inactive. Requested target parameters remain queryable throughout.

Completion means the resources/target parameter state became active at a render boundary, or the worker reported a preparation failure. It does not mean the renderer displayed a frame. `appliedTime` is the animation timeline in 100 ns units; CPU fallback uses the matching frame boundary. `transitionMode` is 0 and progress is 1 on a direct cut.

Preparation runs only when a frame can progress through the bounded render/readback path. A paused graph has a bounded preroll allowance; a lengthy selection can remain pending until playback resumes. The host should display pending status rather than block its UI. Stop/release remains the normal safe shutdown path; release all interfaces and wait for `DllCanUnloadNow` to return `S_OK` before unloading the DLL. It can return `S_FALSE` while the compiler worker is finishing.

Deploy the `VizEffects` directory beside each filter DLL, or share one directory when both DLLs are installed together. New graphs and `GetCatalog` discover both installed samples and the machine-wide managed library. Refresh the catalog when the property frame closes and rebuild the hostâ€™s effect list if its revision changed. Use effect IDs to preserve selection across a refresh. Removing an active effect requests Stereo Ribbon. The manager saves one playback order for both architectures. Use the index order returned by `GetEffect` for Next and Previous. A move changes the catalog revision and preserves the active effect ID. Effects without a saved position follow the ordered effects. Enumerate the returned count. While a selected script is awaiting compilation or cache loading, the filter draws **Compiling . . .** with `activeId = 0` and the pending flag set. It cuts to the selected scene after GPU preparation. Warm switches can continue displaying the outgoing scene during bounded device setup. A fresh worker with ready bytecode can complete setup before delivering its first sample. See the [script guide](../VizEffects/Creating%20effects.md) for reload behavior and diagnostics.

## Host workflow

1. Query v1 normally, then query the optional effects IID; keep ribbon behavior if absent.
2. Enumerate the current catalog and initialize the UI from `GetEffectStatus().requestedId`. A new filter restores the last accepted stable ID from the shared per-user preferences. A settings editor can read this ID from an unconnected filter using [IZPAudVizSettings](Settings.md). Missing, invalid or retired IDs resolve to Stereo Ribbon. Both architectures restore that effect's quality and controls saved through the property page. Explicit host selections still honor the requested quality and reset controls for the active graph.
3. Queue selection before or during playback. Poll status at the host's ordinary UI cadence; never busy-wait on the audio/delivery thread.
4. Fetch requested parameters/revision before an atomic edit. On a stale result refresh and reconcile the user's edit.
5. Show requested versus active/fallback status honestly. Do not present a CPU ribbon as a native scene, or a processed failed request as successful activation.

The Delphi `EffectsProbe.dpr` and native graph effect tests provide executable factory, enumeration, selection and revision examples.

## projectM presets

Family 9 enumerates installed MilkDrop presets through the existing v1 interfaces. Treat IDs as unsigned 32-bit values and use the reported parameter and palette counts. The bundled presets expose one audio gain control and zero palettes. Resonant Tide is `0xD04D0001` and Memories of Green is `0x804861C1` on both architectures. [Plugin packaging and host handoff](../plugins/projectM/README.md)
