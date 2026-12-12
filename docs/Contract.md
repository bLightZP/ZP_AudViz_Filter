# Control, transport, and analysis contract — ABI v1

The ABI v1 record layouts, control IID and three-method vtable are frozen for the supported control surface after Stage E software reconfiguration checks. Product/renderer performance and release qualification remain pending; a stable layout is not a release approval. C++ declarations are in `include/ZPAudViz.h`; matching Delphi 7/10.3 declarations and an executable loading example are in `interop/delphi`. Future incompatible fields/options require a versioned contract; existing reserved input words remain zero. Clients must ignore unknown status/capability flag bits.

## Identity and lifetime

- DLL: native `ZPAudViz.dll`, separated by architecture/configuration directory.
- CLSID: `{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}`.
- Control IID: `{F83B27F3-3F35-4D60-860D-E5E5B2512E73}`.
- Exports include undecorated `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer` and `DllUnregisterServer`, with x86 stdcall and native Windows x64 conventions.
- Aggregation is rejected with `CLASS_E_NOAGGREGATION`.

After installation, a DirectShow host can call `CoCreateInstance(CLSID_ZPAudViz, nullptr, CLSCTX_INPROC_SERVER, IID_IBaseFilter, ...)`. COM resolves the DLL matching the host process architecture. Query `IZPAudVizControl`, configure the filter, add it to the graph and connect its pins by ID.

Hosts bundling their own copy can also load it by absolute path with restricted DLL search flags and use `DllGetClassObject` to obtain the class factory. Retain the module until the graph has stopped, disconnected/removed the filter, and released every pin, interface, factory, sample, and worker. Require `DllCanUnloadNow == S_OK` before `FreeLibrary`. A factory or server lock prevents unload too. No automatic registration, global merit change, or player-specific export is used.

Control/lifecycle calls must be serialized in the owning graph process. Streaming and status sampling may proceed concurrently. The host owns renderer creation, clipping window, monitor selection, viewport/scaling, graph clock and IPC. The filter owns its per-user visualization preferences. COM pointers remain in the graph process.

## ABI layout and methods

All records use packing/alignment 8, explicit 32-bit fields and 64-bit counters, and caller-owned storage. No pointers or variable-length values are present in records. In Delphi 7, `Int64` preserves the bit representation of C++ unsigned 64-bit fields; treat values with the high bit set as bit patterns. The standalone Delphi 10.3 Win64 binding uses `UInt64` for these fields. See the [target-specific Delphi interfaces](../interop/delphi/README.md).

| Record | Size | Relevant offsets |
| --- | ---: | --- |
| Capabilities | 32 | size 0, version 4, defaultResolutionLimit 20, maximumResolutionLimit 24 |
| Configuration | 80 | resolutionLimit 36, seed 40, reserved array 48 |
| Status | 128 | HRESULT 16, generated 40, maxQueueDepth 104, resolutionLimit 112, lastAudioResult 116, analysisMode 120, analysisDrops 124 |

The vtable after `IUnknown` is `GetCapabilities`, `SetConfiguration`, `GetStatus`, all HRESULT based. Initialize `size` to the exact record size and `version` to 1 before calling. Input reserved fields must be zero. Null records return `E_POINTER`; size/version/range/policy errors return `E_INVALIDARG`.

Configuration defaults: 1920×1080 requested monitor size, 1280×720 viewport, 60/1 fps, render policy 0 (hardware D3D11 prototype), seed 1, and `resolutionLimit = ZP_RESOLUTION_1440P` (1440). Requested dimensions may range from 1–16384 on each axis; they are fitted within the selected output bound before any texture/sample allocation. Rational rates must be between 1 and 240 fps; numerator ≤240000, denominator ≤1000000. Viewport values must be nonzero. Other render policies are rejected. ABI v1 uses the default D3D11 adapter and automatic CPU fallback; explicit adapter selection is not an advertised v1 feature.

### Match the viewing area

The media engine owns the renderer's destination rectangle. Report its width and height in **physical pixels**, after DPI conversion, aspect-ratio layout and letterboxing. For example, a 960×540 picture on a 4K monitor produces a 960×540 GPU frame. A 3840×2160 picture produces 2560×1440 at the default limit and 3840×2160 with the 4K limit. Portrait bounds rotate. CPU fallback also fits within 640×360, or 360×640 in portrait. The renderer handles any remaining scaling.

1. For each new graph, apply startup configuration and query the filter for `IZPAudVizViewport` (IID `{52898EC9-78D7-4B5B-A444-D2FB17156F9F}`). Call `SetViewportSize(width, height)` with the first visible picture size **before connecting the video pin** so the initial format and allocation support window growth. An older filter returns `E_NOINTERFACE` and uses its configured output.
2. Whenever layout changes, apply the renderer destination immediately and forward the notification to the thread that owns the graph. Cover interactive drags, fullscreen, DPI/monitor changes, maximize and restore. Report either dimension as zero while hidden or minimized. Forward these two integers through the engine's IPC when the graph runs in another process. Release the interface with that graph.
3. The call returns `S_OK` when the notification is recorded. The filter coalesces changes until the last distinct size has been stable for 250 ms. While dragging it continues delivering the previous format. It then switches the RGB32 format while audio, effect state and the playback clock continue. Renderers with fixed-size surfaces, including EVR, can renegotiate those surfaces on the running pin. During pause the renderer scales the held frame and the filter applies the latest size on resume. Query `IZPAudVizControl::GetStatus` for the accepted source dimensions. If the renderer or allocator declines the new size, playback continues at the last accepted size. The host can keep scaling throughout.

```cpp
// After SetConfiguration, before connecting video. Keep viewport with this graph.
Microsoft::WRL::ComPtr<IZPAudVizViewport> viewport;
if (SUCCEEDED(filter->QueryInterface(IID_PPV_ARGS(&viewport))))
    viewport->SetViewportSize(pictureWidthPx, pictureHeightPx);

// In the layout callback, after setting the renderer destination:
if (viewport)
    viewport->SetViewportSize(visible ? pictureWidthPx : 0, visible ? pictureHeightPx : 0);
```

`SetConfiguration` retains its legacy width/height semantics for hosts that omit viewport notifications. The property page saves the resolution limit and frame rate. Each graph gets its viewing dimensions from the host. A limit-only edit in viewport mode follows the same live resize path. A frame-rate change still requires a video reconnect.

### Automatic resolution

**Properties → Video output → Automatically lower resolution to maintain the frame rate** starts checked. Apply saves the choice across tracks and applies it to a running graph without a reconnect. With the option off, the filter requests the normal capped size again. The CPU fallback then returns to its previous maximum of 15 fps.

The filter checks for repeated missed frame intervals and sustained render pressure. It estimates how many pixels can fit the selected frame interval, reduces both dimensions proportionally and tests the result. After sustained spare capacity it raises the resolution more slowly. The ceiling is the fitted viewing area, or the configured output for hosts that omit viewport notifications. CPU output also respects the 640×360 bound. Changes affect the current graph only. The saved limit, effect quality, target rate and renderer destination stay unchanged.

Keep reporting the actual viewing area. Do not feed the smaller source size from `GetStatus` back to `SetViewportSize`. A reduced raster sets `ZP_STATUS_RESOLUTION_CAPPED`. If the renderer refuses a change, the filter continues with the last working format and stops automatic attempts until a viewport change, a settings toggle or a new video session. Renderers that cannot change format, very heavy fixed work and display refresh limits can prevent the requested rate.

The headless `adaptive_gpu` and `adaptive_cpu` tests inject extra work on the video worker. To check installed renderers with the same load, run `audviz_tests.exe <absolute-path-to-ZPAudVizTest.dll> mpc-adaptive`, `evr-adaptive` or `madvr-adaptive`. The load controls exist only in the private test DLL.

The headless `viewport_gpu` and `viewport_cpu` graph tests check frame timestamps, audio payloads, resize bursts, caps and renderer refusals. For a live renderer check, run `audviz_tests.exe <absolute-path-to-filter-DLL> evr-viewport`, `madvr-viewport` or `mpc-viewport`. The MPC harness also accepts `mpc-script-viewport` and `mpc-projectm-viewport`. These cases use an off-screen renderer and an audio collector. [DirectShow dynamic format negotiation](https://learn.microsoft.com/en-us/windows/win32/directshow/dynamic-format-changes)

Legacy changes to the connected configuration return `ZP_S_RECONNECT_REQUIRED` (0x00040201). The host can apply those changes on video disconnect/reconnect. A reentrant detach can return `ZP_S_OPERATION_PENDING` (0x00040202). Wait for detach to finish before reconnecting.

Status state: 0 stopped, 1 paused, 2 running. Render mode: 0 inactive, 1 D3D11, 2 CPU fallback. Status FPS describes the scheduled cadence, including the reduced CPU cadence when automatic resolution is off; the connected media type retains its nominal frame duration. Flags: local clock 1, prototype 2, resolution capped 4, reconnect required 8, video suspended 16, degraded quality 32, audio fault 64, estimated timing 128. Estimated timing records a missing/invalid audio timestamp endpoint estimate in the current audio epoch, clearing at a fresh stream/flush/segment. `lastVideoResult` and `lastAudioResult` expose failures without dialogs. A healthy audio sample clears the current audio fault. A new video session clears its previous fault; a recovered device can retain its failure result for diagnosis.

Transport counters are cumulative over the object lifetime. `analysisDrops` is a saturating count for the active analyzer session and clears when that session is reset. `analysisMode` identifies inactive (0), real (1), unsupported (2), untimed (3), starved (4), or overloaded (5) selected features. Capabilities bits 2 and 4 advertise audio analysis and CPU fallback. See [Analysis.md](Analysis.md) for format, timing, and fallback behavior. `generated` counts produced GPU/CPU frames; `delivered` counts successful video `Receive` calls, not displayed frames. `readbackNanoseconds` measures submission-to-map elapsed wall time, including queueing; it is not GPU execution time. `copyNanoseconds` counts mapped-row copies. `readbackBusy` counts polling attempts with no ready image, not dropped frames. Queue depth is bounded to two waiting samples plus one in delivery.

## Pins, allocators, and media types

| ID | Direction | Current contract |
| --- | --- | --- |
| input | input | Push-mode audio, `IMemInputPin` |
| audio | output | Same audio type, payload, length, timestamps, media times, and flags |
| video | output | Optional progressive SDR RGB32 generated stream |

Pins enumerate in that order. Hosts must use `FindPin`, direction, and media type. A disconnected video pin performs no GPU work. Failure to connect video leaves a valid audio-only path. Failure to insert audio must restore the original upstream/audio-renderer connection, as demonstrated by the file harness.

Audio connection works input-first and output-first. Only an allocator offered by this filter can be shared; an independently supplied upstream pool uses the copy path so its owner can finish setup before committing it. Otherwise the audio output negotiates its own allocator and copies audio bytes and sample properties; only audio's ordinary downstream/allocator waits are possible on this path. Alignment/prefix/count/size requirements, readonly flags, and actual allocator properties are checked. No gain, decoding, resampling, or synthetic audio is applied to playback. Separate bounded analysis copies can be converted/downmixed/resampled without modifying playback. Opaque/encoded input remains opaque and drives synthetic visuals.

During streaming, audio `QueryAccept` delegates to the actual downstream audio consumer. An attached dynamic type is forwarded unchanged and updates both pin type snapshots only when the sample arrives. Initial stopped negotiation still requires the same complete type, including fixed-size/compression/sample-size semantics. This distinction is necessary for the installed AC3Filter's startup format change. Changes exceeding the current buffer are soft-rejected with status and preserve the valid format; the host must coordinate reconnection for a larger buffer.

Video offers `MEDIASUBTYPE_RGB32` with `VIDEOINFOHEADER2`, followed by `VIDEOINFOHEADER` variants, in bottom-up and top-down orientations. BGRX bytes have an opaque unused fourth byte. Logical rows are width×4; negotiated output stride and mapped GPU RowPitch are validated independently. Padded rows are zeroed, and top-down/bottom-up layouts and sample-attached layout changes are checked against capacity before writes. Structural validation permits benign renderer metadata normalization. The viewport interface can change dimensions during playback; other format changes require coordinated video reconnection; HDR/colorimetry and full display-change qualification remain pending.

Only `audio` exposes an `IMediaSeeking` proxy. It forwards upstream capabilities/queries/commands and HRESULTs through a retained input-peer snapshot, without holding a pin/control lock across the call. `video` and the filter expose no second seeking route. An unsupported/disconnected upstream source has no advertised capabilities; a stable proxy QI does not invent source support. No legacy `IMediaPosition` proxy is advertised. Graph-wide seek/rate traversal through both OS Null Renderers is tested to reach the source once.

The native C++ build must select DirectShow’s `IID_IQualityControl` from `strmiids.lib`, before the conflicting symbol in `uuid.lib`. The CMake `dshow_guids` dependency preserves that order, and full linking avoids a cached provider after link-order changes. The `quality` regression verifies standard typed/explicit IID queries and COM identity on every pin. Audio quality notifications propagate upstream; video quality notifications remain local.

Three staging images use nonblocking `Map`. Commands are explicitly submitted in pairs during running playback and immediately for bounded preroll/draining, without a completion wait. A separate delivery worker owns renderer `Receive`. No lock required by audio Receive is held during renderer delivery, GPU work, worker joins, or queue waits. The control mutex serializes lifecycle changes; audio never acquires it or the video queue mutex. Video quality feedback is handled locally; audio quality feedback follows the upstream audio route.

Negotiated audio/video allocator properties have explicit guards before allocation/commit: audio up to 64 buffers/16 MiB each/64 MiB aggregate, video up to 16 buffers/40 MiB each/128 MiB aggregate, including aligned prefixes. Unsupported constraints fail with an HRESULT; video rejection leaves audio healthy, and failed audio insertion requires the host's original direct path. These are allocation bounds, not measured process/driver memory. See [Lifecycle.md](Lifecycle.md).

## Lifecycle boundary

Stop→Pause prepares up to three bounded video preroll frames, allowing EVR to complete pause. Graph `Run` start and reference clock determine presentation times; the host must supply a consistent Run origin on resume. A scheduled future origin holds the frozen position until the clock reaches it. Pause freezes the visual timeline, resume continues it, and a new segment resets segment-relative time to zero. Frame boundaries use checked integer rational arithmetic; late visual work is skipped. Clock replacement/failure/recovery and backward jumps rebase without visual time reversal. The filter never becomes the graph clock or retimes audio. If no usable graph clock is present, a local QPC continuation is reported in status.

BeginFlush invalidates generations and propagates audio flush immediately; video reset/flush runs on a retained asynchronous control callback. EndFlush/NewSegment reset visual boundaries and the first new video frame is discontinuous. Audio segment parameters remain exact; generated video always uses presentation rate 1. Missing-stop/untimed PCM estimates account for the media rate and set estimated-timing status. Audio EOS waits for preceding audio calls, forwards once and rejects later samples until a new boundary. Flush/stop cancel the EOS wait, and an old Receive cannot overwrite a newer epoch's endpoint. Queued video is clipped/discarded at the final endpoint; samples already given to a renderer cannot be recalled. Ordinary stop flushes/decommits to unblock delivery, joins workers, and releases GPU resources. A third-party renderer that never returns even after flush cannot be safely unloaded in process.

Runtime ownership and software verification are specified in [Runtime-Resilience.md](Runtime-Resilience.md) and [Lifecycle.md](Lifecycle.md). Actual renderer-specific reconnect/presentation qualification, measured synchronization and long-duration durability remain release gates.

## Property page

Query the filter for `ISpecifyPropertyPages`. `GetPages` returns one CLSID, `{78309286-3529-4658-8127-773263B316C1}`. Free the returned array with `CoTaskMemFree`. The page implements `IPropertyPage` and edits one live filter. Open it on the owning engine's UI thread. [DirectShow property-frame example](https://learn.microsoft.com/en-us/windows/win32/directshow/displaying-a-filters-property-pages)

**Standard COM hosts.** Manual registration installs the filter, its property page and its DirectShow category entry for the current user. Call `DllUnregisterServer` on uninstall. For manual installation from a 64-bit command prompt, the commands below use the installed filter paths. Use `/u` for removal.

~~~cmd
%SystemRoot%\SysWOW64\regsvr32.exe "C:\path\to\x86\ZPAudViz.dll"
%SystemRoot%\System32\regsvr32.exe "C:\path\to\x64\ZPAudViz.dll"
~~~

Setup registers both COM classes in the machine registry for each supported architecture. Manual registration uses the current user's registry view. Both publish **ZP AudViz** under CLSID_LegacyAmFilterCategory with an audio input, an audio output, and an RGB32 video output. Its MERIT_DO_NOT_USE setting supports explicit selection and keeps it out of automatic graph building. Setup also clears missing local AudViz server overrides for the installing account. A host can enumerate the category with ICreateDevEnum, bind the filter moniker, and pass the page CLSID to OleCreatePropertyFrame.

**Registration-free hosts.** Query the filter for `ISpecifyPropertyPages2` (`{03481710-D73E-4674-839F-03EDE2D60ED8}`) and call `CreatePage` with the enumerated CLSID. A host that owns the loaded module can also pass the CLSID to that DLL's `DllGetClassObject` and request `IID_IPropertyPage` from its factory. Supply the live filter through `IPropertyPage::SetObjects` and host the returned child page. Release the page, site and factory before unloading the DLL. Existing control and effect interface layouts are unchanged.

**Manage effects** updates the shared library for everyone on this PC. Select an effect and use **Move to top**, **Move up**, **Move down**, or **Move to bottom** to change its position in the playback cycle. You can move Stereo Ribbon too. Each move is saved immediately and keeps the current effect playing. Removing an effect asks for confirmation with **Cancel** selected by default. Stereo Ribbon is always available. Adding a file copies it into `%ProgramData%\ZP AudViz Effects`, shared by 32-bit and 64-bit hosts. Removing a user-added effect deletes its imported copy. Removing an installed sample hides it across the system. The bundled originals stay in the installation folder. Add the original file again to restore it. Removing the active effect switches playback to Stereo Ribbon. Setup, repair and uninstall leave the shared library intact.

**Settings.** The page lists effects installed for the connected filter. Choose an effect, then a parameter to edit its value or named palette. Native effects expose quality profiles. ProjectM renders at the negotiated size. Reset effect controls stages that effect's defaults. Apply remembers the selection and each edited effect's quality, parameter values and palette for the current Windows user. Selecting an effect again on the page recalls its tuning. Cancel discards unapplied edits. Both engine architectures use the same preferences. Saved controls are matched by stable parameter ID and checked against the current script's range and type.

Video settings include the resolution limit, frame rate and [automatic resolution](#automatic-resolution). The 23.976, 29.97 and 59.94 presets select the exact fractional rates. Applying changes remembers the limit and rate across tracks. Older saved width and height fields are ignored.

## Native host settings

Query IZPAudVizSettings, IID {51B83D31-AB06-47FD-ABD7-99739F927539}, on an unconnected instance to read or edit saved preferences. A running instance can refresh them without rebuilding its graph. The new interface is independent of the existing COM vtables. [Method signatures, ABI layouts, flags, conflicts, graph refresh and effect management](Settings.md)
