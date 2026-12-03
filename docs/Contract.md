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

Control/lifecycle calls must be serialized in the owning graph process. Streaming and status sampling may proceed concurrently. The host owns renderer creation, clipping window, monitor selection, viewport/scaling, graph clock, persistent settings, and IPC. COM pointers remain in the graph process.

## ABI layout and methods

All records use packing/alignment 8, explicit 32-bit fields and 64-bit counters, and caller-owned storage. No pointers or variable-length values are present in records. In Delphi 7, `Int64` preserves the bit representation of C++ unsigned 64-bit fields; treat values with the high bit set as bit patterns. The standalone Delphi 10.3 Win64 binding uses `UInt64` for these fields. See the [target-specific Delphi interfaces](../interop/delphi/README.md).

| Record | Size | Relevant offsets |
| --- | ---: | --- |
| Capabilities | 32 | size 0, version 4, defaultResolutionLimit 20, maximumResolutionLimit 24 |
| Configuration | 80 | resolutionLimit 36, seed 40, reserved array 48 |
| Status | 128 | HRESULT 16, generated 40, maxQueueDepth 104, resolutionLimit 112, lastAudioResult 116, analysisMode 120, analysisDrops 124 |

The vtable after `IUnknown` is `GetCapabilities`, `SetConfiguration`, `GetStatus`, all HRESULT based. Initialize `size` to the exact record size and `version` to 1 before calling. Input reserved fields must be zero. Null records return `E_POINTER`; size/version/range/policy errors return `E_INVALIDARG`.

Configuration defaults: 1920×1080 requested monitor size, 1280×720 viewport, 60/1 fps, render policy 0 (hardware D3D11 prototype), seed 1, and `resolutionLimit = ZP_RESOLUTION_1440P` (1440). Requested dimensions may range from 1–16384 on each axis; they are fitted within the selected output bound before any texture/sample allocation. Rational rates must be between 1 and 240 fps; numerator ≤240000, denominator ≤1000000. Viewport values must be nonzero. Other render policies are rejected. ABI v1 uses the default D3D11 adapter and automatic CPU fallback; explicit adapter selection is not an advertised v1 feature.

### Default cap and optional 4K

`width`/`height` describe the requested monitor dimensions. With the default limit, the effective output fits within 2560×1440, rotated to 1440×2560 for portrait. Set `resolutionLimit = ZP_RESOLUTION_4K` (2160) to raise that bound to 3840×2160, rotated in portrait. Preserve aspect ratio using integer scaling and never upscale smaller monitors. An input value of zero also selects the default 1440p bound. Other values are rejected. For example, a 4K monitor defaults to a 2560×1440 output; opting into 4K produces 3840×2160. A 3440×1440 ultrawide fits to 2560×1071 under the default bound; the 4K option can retain its native dimensions.

Capabilities flag `ZP_CAP_RESOLUTION_LIMIT` reports support for this option. Capabilities also return the default (1440) and maximum (2160) limits. Status reports the selected limit and effective dimensions, and sets `ZP_STATUS_RESOLUTION_CAPPED` (4) when the requested monitor dimensions were reduced. Optional 4K is a quality/performance choice, not a 60-fps guarantee. Preserve the caller's monitor dimensions when changing the cap; do not feed the previously capped dimensions back as the physical monitor size.

```cpp
auto config = ZPAudVizDefaultConfiguration();
config.width = monitorPhysicalWidth;
config.height = monitorPhysicalHeight;
config.resolutionLimit = enable4K ? ZP_RESOLUTION_4K : ZP_RESOLUTION_1440P;
// Apply while stopped, before connecting video. Handle reconnect-required explicitly.
```

In Delphi use `Config.ResolutionLimit := ZP_RESOLUTION_4K` for opt-in. The host manages its settings UI, interprocess communication (if applicable) and graph reconnection. The filter also supplies a standard property page.

`SetConfiguration` is legal while stopped or active with video disconnected. With video connected, it stores the new configuration as pending, returns `ZP_S_RECONNECT_REQUIRED` (`0x00040201`), and keeps the current valid format. Disconnect video to apply it, then reconnect/resume the affected peer. A generic `SUCCEEDED()` check is insufficient. Reentrant pin detach can return `ZP_S_OPERATION_PENDING` (`0x00040202`); wait for the old connection to be detached before reconnecting.

Status state: 0 stopped, 1 paused, 2 running. Render mode: 0 inactive, 1 D3D11, 2 CPU fallback. Status FPS describes the active cadence, including the reduced CPU cadence; the connected media type retains its nominal frame duration. Flags: local clock 1, prototype 2, resolution capped 4, reconnect required 8, video suspended 16, degraded quality 32, audio fault 64, estimated timing 128. Estimated timing records a missing/invalid audio timestamp endpoint estimate in the current audio epoch, clearing at a fresh stream/flush/segment. `lastVideoResult` and `lastAudioResult` expose failures without dialogs. A healthy audio sample clears the current audio fault. A new video session clears its previous fault; a recovered device can retain its failure result for diagnosis.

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

Video offers `MEDIASUBTYPE_RGB32` with `VIDEOINFOHEADER2`, followed by `VIDEOINFOHEADER` variants, in bottom-up and top-down orientations. BGRX bytes have an opaque unused fourth byte. Logical rows are width×4; negotiated output stride and mapped GPU RowPitch are validated independently. Padded rows are zeroed, and top-down/bottom-up layouts and sample-attached layout changes are checked against capacity before writes. Structural validation permits benign renderer metadata normalization. Size/cadence changes require coordinated video reconnection; HDR/colorimetry and full display-change qualification remain pending.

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

**Standard COM hosts.** An installer can register the page for the current user by calling the matching DLL's `DllRegisterServer`. Call `DllUnregisterServer` on uninstall. For manual installation from a 64-bit command prompt, the commands below use the installed filter paths. Use `/u` for removal.

~~~cmd
%SystemRoot%\SysWOW64\regsvr32.exe "C:\path\to\x86\ZPAudViz.dll"
%SystemRoot%\System32\regsvr32.exe "C:\path\to\x64\ZPAudViz.dll"
~~~

Each manual call sets the page's `InprocServer32` and apartment threading model under `HKCU\Software\Classes\CLSID` in the matching registry view. The NSIS installer registers the filter and its page under `HKLM\Software\Classes\CLSID` in each supported architecture's view. A host can pass the enumerated page CLSID to `OleCreatePropertyFrame`.

**Registration-free hosts.** Query the filter for `ISpecifyPropertyPages2` (`{03481710-D73E-4674-839F-03EDE2D60ED8}`) and call `CreatePage` with the enumerated CLSID. A host that owns the loaded module can also pass the CLSID to that DLL's `DllGetClassObject` and request `IID_IPropertyPage` from its factory. Supply the live filter through `IPropertyPage::SetObjects` and host the returned child page. Release the page, site and factory before unloading the DLL. Existing control and effect interface layouts are unchanged.

**Settings.** The page lists effects installed for the connected filter. Choose an effect, then a parameter to edit its value or named palette. Native effects expose quality profiles. ProjectM renders at the negotiated size. Reset effect controls stages that effect's defaults. Apply remembers the selection and each edited effect's quality, parameter values and palette for the current Windows user. Selecting an effect again on the page recalls its tuning. Cancel discards unapplied edits. Both engine architectures use the same preferences. Saved controls are matched by stable parameter ID and checked against the current script's range and type.

Video settings accept requested monitor dimensions, a 1440p or 4K resolution limit, and a whole or fractional frame rate such as `60000/1001`. Applying an output edit stores the five video fields together under `HKCU\Software\Inmatrix\ZPAudViz\OutputDefaultsV1`. A new filter uses them through the first pre-connection `SetConfiguration` call, where the player supplies the viewport and seed. Later host reconfiguration remains available. A connected video pin adopts pending output on disconnect/reconnect.
