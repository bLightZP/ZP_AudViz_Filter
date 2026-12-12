# Host settings interface, version 1

Query the existing AudViz filter for **IZPAudVizSettings**, IID **{51B83D31-AB06-47FD-ABD7-99739F927539}**. Create an unconnected instance in the UI process for the editor. A running graph uses its own instance. Older filters return E_NOINTERFACE. [C and C++ declarations](../include/ZPAudVizSettings.h)

The four HRESULT methods follow IUnknown in this order, using stdcall on Win32 and the Windows x64 ABI on Win64.

~~~cpp
HRESULT ReadSettings(uint32_t effectId, ZPSettingsSnapshot* snapshot);
HRESULT CommitSettings(uint64_t expectedRevision, uint32_t count,
                       const ZPSettingsEdit* edits, ZPSettingsResult* result);
HRESULT RefreshSettings(ZPSettingsResult* result);
HRESULT ManageEffects(HWND owner, uint32_t stagedId, ZPSettingsResult* result);
~~~

All records and edit arrays belong to the caller for the duration of the call. Initialize snapshot and result with their exact byte size and version 1. Zero-initialize each edit, including unused fields. HWND is pointer-sized and local to the calling UI process. Each engine process queries its own filter. Only plain data travels over helper IPC.

| Record, pack 8 on both architectures | Size and offsets in bytes |
| --- | --- |
| ZPSettingsSnapshot | 176. Size/version at 0/4, 64-bit revision at 8, startupId/limit/fps numerator/denominator at 16/20/24/28, inspected effectId/quality/flags/count at 32/36/40/44. Eight 16-byte ZPEffectParameterValue entries start at 48. Read the first count entries. |
| ZPSettingsEdit | 24. Five uint32 fields at 0/4/8/12/16 in the order field, effectId, parameterId, first, second. Single-precision value at 20. |
| ZPSettingsResult | 24. Size/version at 0/4, 64-bit revision at 8, flags/effectId at 16/20. |

## Read, edit and commit

1. ReadSettings(0) returns the **saved startup effect**, effective tuning, resolution limit and exact FPS fraction. ReadSettings(id) inspects a different effect without activating it. Separately read snapshots belong to the same baseline when their revisions match.
2. Enumerate effect, parameter and palette names through IZPAudVizEffects. Join values to metadata by stable parameter ID. The snapshot QUALITY_EDITABLE bit (1) enables Low (0), Balanced (1) and High (2). ProjectM renders at the negotiated size and exposes its own parameter metadata. Enumerate GetPalette(effectId, index) up to paletteCount. Its parameterId selects the editor and its id is the numeric value to store. Other integers use whole numbers. Floats use finite values within the declared inclusive range. The page's **Reset effect controls** stages each parameter's defaultValue, including the palette. It preserves quality, selection and output.
3. Stage edits locally. Cancel discards the draft. On Apply, pass only changed fields in one array against the original revision. Use STARTUP explicitly to select a new startup effect. A tuning-only edit can target an inactive effect. Each logical field may appear once. Zero entries with a null pointer checks the revision. Use an exact revision for every commit, including a retry. The maximum batch length is 65,536.
4. On success, take the returned revision and notify each running graph process. Call RefreshSettings on its graph thread. A new graph reads preferences at construction. Use the existing SetConfiguration and SetViewportSize calls to supply initial monitor, seed and viewing dimensions.

| Edit field / change flag | Inputs |
| --- | --- |
| STARTUP (1) | effectId = desired stable effect ID |
| LIMIT (2) | first = 1440 or 2160 |
| RATE (4) | first = numerator, second = denominator. Range 1–240 fps, numerator ≤240000, denominator ≤1000000. Use 24000/1001, 30000/1001 or 60000/1001 for fractional presets. The exact pair is preserved. |
| QUALITY (8) | effectId, first = 0, 1 or 2 on an editable effect |
| PARAMETER (16) | effectId, parameterId, float value (also used for palette IDs) |

Commit stores all edits and their revision in one HKCU registry value. A per-user writer lock protects the revision comparison and write across processes, sessions and architectures. Reads honor the older LastEffectId, OutputDefaultsV2/V1 and per-effect tuning values. Both architectures and the standalone property page share the same preferences. Deploy the two matching DLLs together and recreate any filters still loaded from an older version. Earlier DLLs write legacy values and cannot participate in revision checks. The legacy SelectEffect call still remembers the selected ID and can invalidate a draft. It does not broadcast a switch to other graphs. Runtime SetParameters and ResetDefaults affect only their graph.

The [automatic resolution](Contract.md#automatic-resolution) preference is editable through the filter property page. A change increments the shared revision. Version 1 host edits preserve the preference, and `RefreshSettings` reads it without a new edit field or flag. The reported width and height can change while the saved resolution limit stays the same.

| Commit result | Meaning and action |
| --- | --- |
| S_OK | Entire batch saved. Flags identify actual changes. Result effectId is the sole affected effect ID, or zero for global-only changes or multiple IDs. |
| S_FALSE | Empty or identical batch. No write or revision increment. |
| ZP_E_EFFECT_STALE (0x8007051A) | The revision changed. The result carries the current revision. Re-read and compare the fields the user edited before reapplying. |
| ZP_E_EFFECT_NOT_AVAILABLE (0x80040221) | An effect disappeared. Re-enumerate and reconcile the draft. |
| E_INVALIDARG / E_POINTER | Invalid field, duplicate, unsupported quality, out-of-range value, bad structure header, or missing required pointer. |
| ZP_E_SETTINGS_STORAGE (0x80040228) | Settings could not be read, locked or written. Keep the draft and retry after resolving the storage problem. |
| E_OUTOFMEMORY | Allocation failed. |

A failed commit saves none of the batch and queues no playback work. Re-read after a lost IPC reply before retrying. A successful commit remains saved if a later graph refresh or reconnect fails. Revisions are unsigned 64-bit tokens independent of render serials and catalog revisions.

## Graph refresh

RefreshSettings rediscovers the library and compares saved field revisions with those already seen by this instance. Notifications can coalesce. An explicit startup change and edits applicable to the requested effect enter the existing render-boundary queue. Unrelated transient effects, seed, tuning and the host-owned physical viewport survive a limit-only edit. In viewport mode the cap uses the existing settled-resize path. Refresh never writes preferences. S_OK means saved changes were handled. S_FALSE means no saved fields needed applying. Read result effectId in either case because catalog removal may already have switched the graph to Ribbon. GetEffectStatus reports actual presentation.

**ZP_S_RECONNECT_REQUIRED (0x00040201)** and the RECONNECT bit (64) indicate pending video configuration. A connected rate change continues at its old cadence until the video pin reconnects. Repeated refreshes continue to report pending. A new graph negotiates the saved rate. The graph owner chooses when to reconnect. Keep settings, catalog and UI calls off streaming callbacks. Mutations can return VFW_E_WRONG_STATE during a streaming callback.

## Effect manager

Call ManageEffects on the UI thread with a valid owner HWND from the same process and the staged ID (zero uses the saved selection). Adding, removing, or reordering effects updates the machine-wide library immediately, including when the editor later cancels. After a reorder, enumerate `GetEffect` in index order to refresh the playback cycle and keep the selection by effect ID. S_OK and LIBRARY (32) report a change made in this dialog. S_FALSE means the dialog made no changes. Refresh the catalog, re-read settings, and notify graph processes on change. Result effectId is the surviving staged ID or Stereo Ribbon (1). RefreshSettings falls back to Ribbon when the graph's effect has disappeared. A missing saved startup ID also resolves to Ribbon on read. If reading preferences fails after a library operation, the LIBRARY bit still tells the editor to refresh. E_INVALIDARG rejects missing and foreign owner windows. E_FAIL indicates the modal dialog could not be opened. If a script is removed during editing, refresh the catalog even when the user cancels the preference draft.

## Source audio and video

Insert AudViz on the selected decoded audio connection. Reconnect its audio output to the original audio sink and its independent RGB32 output to a visualization sink. Keep source video connected to its own renderer. The filter has one audio input. Track selection, window placement, source-video composition and helper IPC belong to the host.

A live radio source can supply non-seekable audio. Unsupported audio analysis, missing samples or insufficient timing information can lead to synthetic visuals. Precise audio response requires usable decoded PCM and timing. If a type cannot connect, restore the original audio route. [Pin, analysis and seeking contracts](Contract.md)

## Overlay over source video

The normal RGB32 pin supplies a complete opaque picture. The host can control its opacity independently of the filter. The [test presenter](../tests/graph/OverlayCases.h) routes the two streams from an AVI splitter to a source EVR and the AudViz audio input. A silent audio sink receives the original PCM. A separate sink receives visualization samples.

1. Give the source renderer its own picture window. In the same host UI process, place a sibling layered child over the exact physical picture rectangle, above the source child. Use WS_EX_LAYERED, WS_EX_TRANSPARENT and WS_EX_NOACTIVATE. Return HTTRANSPARENT for WM_NCHITTEST and MA_NOACTIVATE for WM_MOUSEACTIVATE. Use SWP_NOACTIVATE for position and visibility changes.
2. Copy each delivered RGB32 sample before releasing it and post a coalesced message to the UI thread. Retain the newest frame. Interpret the negotiated VIDEOINFOHEADER/VIDEOINFOHEADER2, signed bitmap height, stride and source rectangle. Update these when a dynamic media type arrives. The prototype negotiates a fixed 160 by 90 rectangle with no padding and passes its signed bitmap header to SetDIBitsToDevice. A host that scales the picture can use StretchDIBits to fill its destination.
3. Paint the entire layer. SetLayeredWindowAttributes(layer, 0, alpha, LWA_ALPHA) uses one opacity across every pixel. Use byte values 64, 128, 191 and 255 for 25%, 50%, 75% and 100%. Dark pixels remain opaque at 255. A color key or luminance mask would punch holes in the image. For audio-only playback use 255. Hide the layer when the video-visualization checkbox is off. The source-video route keeps playing.
4. In a helper-engine setup, keep presentation and its HWND in the same process. A host presenting in a different process needs its own frame transport and synchronization. Send settings and geometry over the existing player IPC. No additional filter COM interface is required for opacity.

Layered child windows require Windows 8 or later and a compatible application manifest. The capture harness uses Windows Graphics Capture on a DWM-cloaked test window. Window capture is for verification only. The tested renderer path is windowed EVR with 8-bit RGB32 on Windows 10 22H2 (build 19045.7846). Exclusive fullscreen, borderless fullscreen, HDR, protected content, madVR and MPC-VR overlay presentation are unverified. A host must validate any renderer mode that bypasses ordinary desktop composition. [Windows layered-window opacity](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setlayeredwindowattributes) · [Layered windows and input](https://learn.microsoft.com/en-us/windows/win32/winmsg/window-features#layered-windows)

## Reproducing the checks

Use a clean test ProgramData directory for factory-catalog checks. Registry edits happen under disposable test profiles. From the project root, run the following after building both Release architectures. Use the equivalent opposite order to verify the other cross-process direction.

~~~powershell
$savedProgramData = $env:ProgramData
try {
    $env:ProgramData = [IO.Directory]::CreateDirectory((Join-Path $PWD 'out/settings-test-machine')).FullName
    .\tools\Test-Headless.ps1 -Architecture all -Configuration Release
    $x86 = (Resolve-Path out/x86-release).Path
    $x64 = (Resolve-Path out/x64-release).Path
    & "$x86/audviz_tests.exe" "$x86/ZPAudViz.dll" settings-cross $x64
    & "$x64/audviz_tests.exe" "$x64/ZPAudViz.dll" overlay
} finally {
    $env:ProgramData = $savedProgramData
}
~~~

The settings tests cover unconnected editing, edit validation, conflict reporting, changes shared with the native property page, per-user cross-bitness tuning, viewport preservation, delayed FPS, idempotence and fallback after removal. The overlay test checks source EVR timestamps, PCM payload, continuing visualization delivery and captured pixels at all four opacity levels. At 100% it checks every pixel, including the dark areas, with a three-level per-channel tolerance. Production binaries are built into out/x86-release/ZPAudViz.dll and out/x64-release/ZPAudViz.dll. Pair each DLL with the existing runtime assets in its build directory.

### Handoff verification

Both Release builds passed all 53 headless tests and the Delphi standalone probe for their architecture. The cross-process tests passed with Win32 writing and Win64 reading and committing, and with the roles reversed. For windowed EVR, both builds matched the expected blend at 25%, 50% and 75% across the 11,552-pixel comparison region. At 100% all 14,400 pixels matched the visualization within the per-channel tolerance. The selected PCM, source picture and visualization continued advancing during opacity changes.
