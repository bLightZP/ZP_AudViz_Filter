# Filter lifecycle


## Seeking and rate

Only the `audio` output exposes `IMediaSeeking`. Its stable proxy retains the currently connected upstream input peer for each call, then releases pin locks before querying/calling it. It forwards capabilities, formats, positions, duration, rates, availability, preroll and HRESULTs unchanged. Disconnected/unsupported sources advertise no capabilities. `video` and the filter do not expose another seeking route. No legacy `IMediaPosition` proxy is advertised.

The graph-manager regression connects both outputs to OS Null Renderers while stopped and verifies one upstream seek and rate call per graph-wide request. These renderers discard data and neither display pixels nor play sound; see Microsoft's [Null Renderer documentation](https://learn.microsoft.com/en-us/windows/win32/directshow/null-renderer-filter). A concurrent query/detach test verifies that a retained old peer remains alive without blocking disconnection.

Audio `NewSegment` parameters and samples remain unchanged. Generated video uses segment-relative presentation timestamps and rate 1, independent of the media playback rate. New segments reset visual time to zero; pause freezes it and resume continues from the frozen position. This follows the distinction between media position and segment-relative stream time in Microsoft's [New Segments documentation](https://learn.microsoft.com/en-us/windows/win32/directshow/new-segments).

Missing-stop/untimed understood PCM durations account for the segment rate. For example, 10 ms of PCM represents 20 ms of presentation at 0.5× and 5 ms at 2×. Fully supplied sample timestamps remain authoritative. Unrepresentable estimates use the coarse clock continuation; audio is not changed. The tests exercise 0.5× and 2× and forward unsupported upstream rate errors without inventing support.

## Clocks, flush and EOS

Clock replacement, failure/recovery and backward clock jumps rebase to a monotonic visual continuation. Pause stops clock advancement, including local-QPC fallback. The host's Run origin remains authoritative: a scheduled future start holds the frozen position until that origin, rather than being treated as a backward-clock fault. Checked/saturating arithmetic protects extreme reference-clock values and growing rational frame indices. Manual fixture clocks test these properties without measuring presentation or throughput.

Audio has a separate boundary epoch from video-device/session generations. A Receive entered before flush/seek/stop cannot overwrite the new segment's endpoint when it eventually returns. EOS rejects further samples, waits for preceding audio calls, and forwards once. Flush/stop wake and cancel that wait; the EOS path never holds its boundary lock while waiting for audio to drain. Downstream flush/segment/EOS and clock callbacks receive the same reentrancy protection as Receive: Stop/disconnect defer, and unsupported reentrant mutations reject instead of joining/waiting on themselves.

Known sample endpoints bound queued video at EOS: frames beyond the endpoint are discarded and a spanning queued frame is clipped. Samples already handed to a renderer before EOS became known cannot be recalled; bounded preroll/look-ahead remains subject to actual presentation/synchronization qualification. Untimed opaque audio uses a coarse clock endpoint and makes no sample-accurate synchronization promise.

Status flag `ZP_STATUS_ESTIMATED_TIMING` (128) indicates a missing/invalid timestamp endpoint estimate in the current audio epoch. It clears at a fresh stream/flush/segment. Record layouts and the control vtable remain unchanged. Precise measured synchronization remains a qualification task.

## Allocation and reconfiguration bounds

Allocator guards validate requested and actual properties before allocation/commit. They include alignment rounding and prefixes, and prevent hostile allocator requests from triggering unbounded allocations:

| Pool | Buffers | Maximum bytes per buffer | Aggregate aligned payload |
| --- | ---: | ---: | ---: |
| Audio | 64 | 16 MiB | 64 MiB |
| Video | 16 | 40 MiB | 128 MiB |

Alignment is limited to 65,536 bytes and prefix to 1 MiB. The normal four-buffer optional 4K RGB32 pool fits the video guard. Excessive constraints fail with an HRESULT before allocation/commit; a video rejection leaves healthy audio running. If an audio producer/consumer requires an unsupported pool, insertion must fail and the host must restore the direct audio path. These are allocation-property bounds, not measured whole-process/driver memory usage or a demonstrated 4K memory/performance pass.

Media-type queries take a coherent configuration snapshot. Audio dynamic-type queries retain their peer across concurrent detach. Simulated host resolution/viewport changes cover landscape, portrait, ultrawide and rational cadence: the connected output stays valid until the host coordinates a video-only reconnect, while audio samples remain exact. No monitor or Windows settings are changed. ABI v1 selects the default D3D11 adapter; explicit adapter selection and real DPI/adapter transitions are not advertised as tested capabilities.

## Verification and remaining limits

The headless suite includes `seeking`, `lifecycle_boundaries`, `display_configuration` and `module_reload` in addition to the nine Stage D tests. Reload performs eight complete audio-only load/create/connect/run/stop/release/unload iterations per configuration. Every native graph case now explicitly requires `DllCanUnloadNow == S_OK`; a leaked object fails the test instead of merely printing a destructor diagnostic. This is bounded regression coverage, not Stage F's 1,000-cycle/eight-hour qualification.

Optional process-local MSVC AddressSanitizer builds live in separate `out/*-asan` directories and are never deployment artifacts:

```powershell
.\Build.ps1 -Architecture all -Configuration Release -AddressSanitizer -SkipTests
.\tools\Test-Headless.ps1 -Architecture all -Configuration Release -AddressSanitizer
```

The build adds instrumentation and copies the local ASan runtime beside test binaries; ordinary builds retain the static CRT and OS-only deployment dependencies. No driver/global verifier setting changes. See Microsoft's [ASan build documentation](https://learn.microsoft.com/en-us/cpp/sanitizers/asan) and [runtime requirements](https://learn.microsoft.com/en-us/cpp/sanitizers/asan-runtime). Sanitizer passes cover errors encountered by these cases; they do not prove absence of all races/leaks or validate uninstrumented third-party renderers.
