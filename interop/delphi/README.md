# Delphi interface files

Copy the one standalone unit matching your target into the application's source/search path:

| Compiler and target | File | Uses clause |
| --- | --- | --- |
| Delphi 7, Windows 32-bit | [ZPAudViz32.pas](ZPAudViz32.pas) | `uses ZPAudViz32;` |
| Delphi 10.3, Windows 64-bit | [ZPAudViz64.pas](ZPAudViz64.pas) | `uses ZPAudViz64;` |

Each file contains the complete custom API: CLSID/IIDs, the control, effects and viewport interfaces, fixed-size records, flags, HRESULTs, quality/seed/transition constants, pin IDs, typed DLL export declarations and record initializers. They require only standard Windows/COM RTL units. No companion `.pas` or `.inc` file is needed. Both are ASCII without a BOM and use CRLF.

Use a DLL with the same bitness as the host: `out/x86-release/ZPAudViz.dll` for Delphi 7 Win32, or `out/x64-release/ZPAudViz.dll` for Delphi 10.3 Win64. The units reject the wrong target at compile time. Select exactly one binding; avoid combining it with the legacy `ZPAudVizControl`/`ZPAudVizEffects` units in the same uses clause.

## Viewport notifications

Keep an `IZPAudVizViewport` reference on the media-engine graph thread. Query it from each new filter instance. Before connecting video, call `Viewport.SetViewportSize(WidthPx, HeightPx)` with the physical dimensions of the displayed picture. Repeat after destination, fullscreen or DPI changes. Pass `0, 0` on minimize. [Sizing and notification contract](../../docs/Contract.md#match-the-viewing-area)

## Using the API

For an installed filter, add `ZPAudVizHost` to your uses clause and call `ZPAudVizCreateFilter(IID_IBaseFilter, Filter)`. The same unit supplies `ZPAudVizReadEffectName(Effects, Index, Name)`, which handles the two calls needed to read a UTF-16 name. [Graph integration and examples](../README.md)

The framework's existing DirectShow declarations provide `IBaseFilter`, `IPin`, `IGraphBuilder` and the other standard graph interfaces. These files provide the filter's custom interfaces; they do not redeclare the framework's DirectShow types.

Load the DLL by absolute path with restricted dependency search, resolve `DllGetClassObject`/`DllCanUnloadNow` using `TZPAudVizDllGetClassObject`/`TZPAudVizDllCanUnloadNow`, create the filter through `IClassFactory`, and query `IID_IZPAudVizControl` and `IID_IZPAudVizEffects`. [StandaloneProbe.dpr](StandaloneProbe.dpr) is a complete loading and API example that builds under both compilers.

Initialize configuration and request records with the supplied helpers:

```pascal
ZPAudVizDefaultConfiguration(Config);
{ Fill monitor/viewport dimensions; the default output cap is 1440p. }
Hr := Control.SetConfiguration(Config);

{ On a user selection; new media already restores the saved stable ID. }
ZPAudVizInitEffectSelection(Selection);
Selection.EffectID := ChosenEffectID;
Selection.Quality := ZP_EFFECT_BALANCED;
Hr := Effects.SelectEffect(Selection, Serial);
```

Enumerate IDs with `GetCatalog`/`GetEffect`; persist the returned ID, not the enumeration index. Use `ZPAudVizInitCapabilities`, `ZPAudVizInitStatus` and the corresponding `ZPAudVizInitEffect...` procedures for query records. The selection initializer defaults to ribbon, Balanced quality, a legacy 1500 ms transition request (current filters cut directly) and configuration seed, with `ZP_EFFECT_ANY_REVISION` for an unconditional selection. After initializing a parameter batch, fill its effect ID, count and exact revision from `GetParameters`. `SetParameters` and `ResetDefaults` require an exact revision.

Names always use **UTF-16 `PWideChar`**, including under Delphi 7. Buffer capacities and required lengths include the NUL terminator. Zero-capacity queries return `HRESULT($8007007A)` and the required count. Parameter-value capacities count records. Reserved input words must remain zero; the initializers clear them. Methods return explicit HRESULTs and use `stdcall`, rather than `safecall` exceptions.

Check successful status codes explicitly: `ZP_S_OPERATION_PENDING` means a request is queued; `ZP_S_RECONNECT_REQUIRED` means the host must apply its normal graph reconnection procedure. They are positive HRESULTs. Keep the module loaded until the graph has stopped and every filter, pin, sample, interface and factory reference is released, then require `DllCanUnloadNow = S_OK` before `FreeLibrary`.

`TZPAudVizUInt64` is `Int64` in Delphi 7, preserving all unsigned 64-bit wire bits, and `UInt64` in Delphi 10.3 Win64. Use the named revision sentinel and preserve seed/counter bit patterns in Delphi 7. `AppliedTime` is signed `Int64` in both units. No pointer-sized integers, strings, Delphi enums or Boolean fields appear in ABI records.

Core ABI v1 remains frozen. The separate Milestone 2 effect-control API is still provisional until Stage H; these bindings match the current implemented DLL. See the [core contract](../../docs/Contract.md) and [effect-control contract](../../docs/EffectControl.md). Player integration remains in the media-engine project.

## Validation

Run `tools/Test-Delphi.ps1` from the repository root. It builds with the installed Delphi 7 `dcc32` and Delphi 10.3 `dcc64`, then checks the legacy and standalone bindings against matching Debug/Release DLLs. Standalone checks cover every record layout and COM method, the installed catalog entries, UTF-16 buffers, unsigned seed bit patterns, revisions, COM identity and clean unload. They use stopped filter instances and do not run a renderer or performance benchmark.

## Settings editor

Both standalone units declare IZPAudVizSettings, the fixed-size records, flags and initialization helpers. Query an unconnected filter in the UI process. Query the running filter separately in its graph process.

~~~pascal
OleCheck(EditorFilter.QueryInterface(IID_IZPAudVizSettings, Settings));
ZPAudVizInitSettingsSnapshot(Saved);
OleCheck(Settings.ReadSettings(0, Saved));
{ Pass a stable effect ID to browse its tuning without activating it. }
ZPAudVizInitSettingsEdit(Edit);
Edit.Field := ZP_SETTINGS_RATE;
Edit.First := 30000;
Edit.Second := 1001;
ZPAudVizInitSettingsResult(Change);
HR := Settings.CommitSettings(Saved.Revision, 1, @Edit, Change);
if HR = ZP_E_EFFECT_STALE then
  OleCheck(Settings.ReadSettings(0, Saved))  { compare before reapplying }
else
  OleCheck(HR);
~~~

After a successful commit, notify the graph process. Initialize a fresh result and call GraphSettings.RefreshSettings(Change) on the graph thread. Test for ZP_S_RECONNECT_REQUIRED explicitly before the generic success check. Continue at the negotiated rate until a suitable video reconnect. On the UI thread call Settings.ManageEffects(Form.Handle, StagedID, Change) for the local effect library dialog. Change.EffectID returns the surviving staged selection. Refresh the catalog when (Change.Flags and ZP_SETTINGS_LIBRARY) <> 0. [Exact signatures, field ownership, sizes, defaults and HRESULTs](../../docs/Settings.md)
