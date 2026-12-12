# Runtime resilience contract

The filter owns no settings, warning, or error window. Recoverable visualization failures are reported by `GetStatus`, without a filter-originated `EC_ERRORABORT` or a failing audio `Receive`. The production DLL does not install a process-wide exception handler, alter the host's error policy, or hide a genuine downstream audio failure.

## Connections and ownership

Video production and delivery retain the connected pin, `IMemInputPin`, allocator, format layout, and configuration for each session. Disconnect stops and joins that session before releasing its pin resources. Video has a separate pin lock; its flush, GPU disposal, and worker joins do not take the audio streaming lock. A peer-first disconnect suspends visualization and reports reconnect-required. Captured COM references keep an old peer alive while an already-entered call returns.

Audio delivery retains a route snapshot and counts calls in flight. Detach removes that route, flushes/decommits the old audio connection, and drains its calls before releasing pin resources. Samples arriving in a connection gap return `S_FALSE`. Healthy samples keep their exact bytes, sample properties, attached type, and timestamps. An active reconnect rebuilds the route and commits the new output allocator. The upstream source still owns activation of an independently supplied allocator.

Our pins permit coordinated reconnection while this filter remains active. The host must block the affected branch's data flow and stop/disconnect a third-party peer that does not support dynamic reconnection. This is not a promise that every renderer supports an arbitrary active `Connect`. No unimplemented `IPinConnection` or `IGraphConfig` protocol is advertised. The host must disconnect both ends, reconnect, and resume the affected peer. Reconnecting video does not require stopping audio.

## Format and configuration changes

Supported in-band audio changes are accepted only when downstream accepts the type and the current output buffer can hold its sample requirements. Both pin snapshots are prepared before swapping metadata. A physical input reconnection requires the same complete type as an existing audio output; changing only that input would leave its consumer on the old format, so a different type requires coordinated output reconnection. A change requiring a larger buffer is soft-rejected with `S_FALSE` and `lastAudioResult`; the previous valid format remains intact. The host can coordinate reconnection. Subsequent valid samples recover without a dialog.

RGB32 proposals validate logical dimensions, progressive frame duration, orientation, bit depth, compression, format-block length, source rectangle, stride, and required bytes. Wider surfaces are accepted as padding only when `rcSource` retains the logical picture. Each destination sample is checked before copying; padding is zeroed. Attached allocator format changes are validated and retained for subsequent samples. A buffer/type mismatch suspends only video and requests reconnection.

`SetConfiguration` can be used while active with video disconnected. With video connected, it stores a pending normalized configuration and returns `ZP_S_RECONNECT_REQUIRED`. Status continues to describe the valid current connection. Disconnecting video applies the pending configuration before the next negotiation. The host decides when to reconnect in response to a display change.

## Flush, clocks, and faults

Audio flush/boundary calls enqueue video reset work on a retained thread-pool callback, so a slow video `BeginFlush` does not block the audio caller. Generations invalidate stale work. A reset coalesces requests, drains the old session, and starts a fresh session only while active and outside an audio flush. A pending Stop takes precedence. The callback retains the filter and module through completion.

Stop or disconnect called reentrantly from a downstream `Receive` is deferred to avoid joining the current worker or waiting for the current audio call. Reentrant disconnect returns `ZP_S_OPERATION_PENDING`; the host must observe completion before reconnecting. Other connection/configuration mutations belong on the host control thread, not inside a streaming callback.

This callback guard also covers downstream flush/segment/EOS calls and reference-clock callbacks. Repeated reentrant Stop while already stopping does not endlessly reschedule cleanup. Audio EOS drains preceding Receive calls without holding a boundary lock; flush/stop cancel that wait. A separate audio boundary epoch prevents old calls from changing a newer endpoint. Queued video is clipped/discarded against a known EOS endpoint; already-delivered preroll cannot be recalled.

Clock references are acquired safely across replacement. A new clock domain is offset to the current visual presentation timeline. Missing/failing clocks use a QPC continuation and set the local-clock flag. Missing audio timestamps use a bounded presentation estimate for video EOS; audio is never retimestamped. This estimate is not a claim of sample-accurate synchronization for untimed compressed streams.

Pause freezes that timeline; resume continues without resetting to zero. New segments reset presentation time independently of media position. Missing-stop/untimed PCM duration estimates honor the segment rate and set status flag 128 (`ZP_STATUS_ESTIMATED_TIMING`), clearing at the next stream/flush/segment. Checked arithmetic handles extreme clocks/durations without overflow.

Window layout notifications are independent of device loss and audio stream boundaries. A settled viewport change preserves frame timing, the active effect and its feedback. If a downstream pin declines a larger or smaller picture, the renderer continues scaling the accepted picture. [Media-engine notification](Contract.md#match-the-viewing-area)

D3D11 failure triggers at most two device recreation attempts per session. Persistent loss or unavailable hardware selects a CPU ribbon at up to 640×360 (rotated for portrait) at the selected frame rate. Turning off [automatic resolution](Contract.md#automatic-resolution) restores the 15 fps CPU fallback ceiling. When GPU and CPU sizes differ, the filter initializes the GPU before the initial video connection and hands that device to the rendering worker. If initialization fails, the renderer can negotiate the CPU raster and allocator size immediately. Each CPU sample contains the native raster. On a live size change the output pin asks the renderer to accept the smaller RGB32 format and announces it on the first accepted sample. If the renderer declines, the filter reports video suspended and reconnect required, keeps audio running, and offers the CPU size when video reconnects. A fresh session retries hardware and can restore the configured GPU format when the renderer and allocator support it. If samples cannot be allocated or a worker fails, video is suspended and sends its own EOS to complete renderer preroll. Repeated downstream video delivery errors also suspend the video branch.

## Analysis boundaries

Capture never waits for analysis progress or queue capacity. It retains the generation at Receive entry, and rendering selects only matching-generation history, including while an asynchronous flush/reset is pending. Extreme start-only timing falls back without altering audio properties. Analysis session ownership and worker shutdown follow video-session lifetime; audio-only mode allocates no analyzer. See [Analysis.md](Analysis.md).

## Test-only faults

`ZPAudVizTest.dll` is a separate build, excluded from deployment packages. Its private interface simulates hardware unavailability and device removal by injecting failure HRESULTs, plus video allocation failure, delivery failure, and a C++ worker exception. It does not remove/disable hardware or reset the Windows graphics driver. The production DLL rejects that IID. Test-only termination diagnostics print a stack and exit with a failing code instead of showing a CRT dialog; production never installs those diagnostics.



The imported BaseClasses debug assertions now write to the debugger without creating dialogs or debugger breaks when no debugger is attached. Upstream source hashes and local modifications are documented under `third_party`.

## Verification limits

The deterministic suite covers active branch detach/reconnect, audio gaps, input reconnect, pending configuration, rejected buffer growth, padded/top-down video, clock replacement/failure/removal, peer-first disconnect, slow video flush, reentrant Stop, bounded device recovery, CPU fallback, allocation/delivery/worker faults, exact audio integrity, and absence of filter-originated fatal graph events. CTest runs production resilience and private fault tests in both architectures and configurations.


In-process code cannot safely kill a third-party renderer that never returns from `Receive` or `BeginFlush`, or recover a host process from that DLL's memory corruption. Peers must obey DirectShow flush/shutdown rules and sources must serialize NewSegment with their streaming calls. Long-duration memory, measured synchronization and actual renderer-specific dynamic reconnection qualification remain release gates. Actual hardware-disruption tests are excluded on this PC and must not be reported as verified by simulation. Stop the graph, release interfaces, and wait for `DllCanUnloadNow == S_OK` before unloading.
