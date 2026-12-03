# Integrating ZP AudViz into a DirectShow host

| Language | Files to use |
| --- | --- |
| C++17 or C11 | Add the repository’s `include` directory to your include path and include [ZPAudVizHost.h](../include/ZPAudVizHost.h). It exposes the COM interfaces, the configuration and selection defaults, the pin IDs and registered activation. Link `ole32.lib` and `strmiids.lib`. |
| Delphi | Use [ZPAudViz32.pas](delphi/ZPAudViz32.pas) for Win32 or [ZPAudViz64.pas](delphi/ZPAudViz64.pas) for Win64. The optional [ZPAudVizHost.pas](delphi/ZPAudVizHost.pas) selects the matching unit and supplies registered activation and UTF-16 effect-name lookup. [Delphi usage](delphi/README.md) |
| C# and other .NET languages on Windows | Include [ZPAudViz.cs](dotnet/ZPAudViz.cs) in a C# project, or compile it into a class library and reference it from another .NET language. It uses built-in COM interop and has no package dependencies. |

## Connect the graph

1. Initialize COM on the thread that owns the graph. Install the filter for the architecture of the **host process**. The standard class factory returns one filter instance for both audio and visualization.
2. Create the filter, query `IZPAudVizControl`, configure the output, then add the filter to your graph. Use the host framework’s existing `IBaseFilter`, `IPin` and `IGraphBuilder` interfaces.
3. Query the optional viewport interface and send the initial physical picture size before video connection. Keep sending the renderer destination dimensions on layout changes, including restore, fullscreen and DPI transitions. [Viewport notification and C++ example](../docs/Contract.md#match-the-viewing-area)
4. Connect the decoded audio output to the filter’s `input` pin. Connect the filter’s `audio` output to the audio renderer and its `video` output to the video renderer. Audio samples pass through. If video setup fails, the host can restore its normal audio route.
5. Query `IZPAudVizEffects` on the same instance to enumerate the catalog, read the current selection, or customize an effect. To show settings, query `ISpecifyPropertyPages` on that instance and pass its page IDs to `OleCreatePropertyFrame`.

The registered class is `{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}`. Hosts that bundle their own DLL can load the matching binary by absolute path and use `DllGetClassObject`. Keep the DLL loaded until the graph and all outstanding references have been released and `DllCanUnloadNow` returns `S_OK`. [Activation, pin negotiation and property pages](../docs/Contract.md)

## C++

This function takes a graph owned by the caller. COM smart pointers release the local references. After a successful `AddFilter`, the graph holds its own reference.

```cpp
#include <ZPAudVizHost.h>
#include <wrl/client.h>

HRESULT AddVisualization(IGraphBuilder* graph) {
    Microsoft::WRL::ComPtr<IBaseFilter> filter;
    HRESULT hr = ZPAudVizCreateFilter(filter.GetAddressOf());
    if (FAILED(hr)) return hr;

    Microsoft::WRL::ComPtr<IZPAudVizControl> control;
    hr = filter.As(&control);
    if (FAILED(hr)) return hr;

    auto config = ZPAudVizDefaultConfiguration();
    hr = control->SetConfiguration(&config);
    if (FAILED(hr)) return hr;
    return graph->AddFilter(filter.Get(), L"Audio visualization");
}
```

## C

C uses the same headers and record layouts. Call COM methods through `lpVtbl`, passing the interface as the first argument.

```c
#include <ZPAudVizHost.h>

HRESULT AddVisualization(IGraphBuilder* graph) {
    IBaseFilter* filter = NULL;
    HRESULT hr = ZPAudVizCreateFilter(&filter);
    if (FAILED(hr)) return hr;
    hr = graph->lpVtbl->AddFilter(graph, filter, L"Audio visualization");
    filter->lpVtbl->Release(filter);
    return hr;
}
```

## Delphi

Add `ZPAudVizHost` and your DirectShow framework to the uses clause. To refer to the custom interface or record types in your own code, also import the architecture-specific unit. The example uses `OleCheck` from `ComObj` to raise on a failed HRESULT.

```pascal
procedure AddVisualization(const Graph: IGraphBuilder);
var
  Filter: IBaseFilter;
begin
  OleCheck(ZPAudVizCreateFilter(IID_IBaseFilter, Filter));
  OleCheck(Graph.AddFilter(Filter, 'Audio visualization'));
end;
```

## .NET

The returned COM object supports the standard DirectShow interfaces as well as the custom interfaces. Cast this same object to the `IBaseFilter` type supplied by your DirectShow framework when adding it to your graph.

```csharp
using System.Runtime.InteropServices;
using ZPAudViz.Interop;

object filter = AudViz.CreateFilter();
var control = (IZPAudVizControl)filter;
var config = Configuration.Create();
Marshal.ThrowExceptionForHR(control.SetConfiguration(ref config));

var effects = (IZPAudVizEffects)filter;
var catalog = EffectCatalogInfo.Create();
Marshal.ThrowExceptionForHR(effects.GetCatalog(ref catalog));
```

## Working with effects

Initialize each request and query record with its size and version. Zero the reserved fields. Enumerate stable effect IDs with `GetCatalog` and `GetEffect`. For a name, first pass a null buffer and zero capacity. The expected result is `0x8007007A` with the required number of UTF-16 code units, **including the terminator**. Allocate that capacity and repeat the call. For `GetParameters`, capacity counts parameter records. Check the advertised parameter and palette counts before requesting a descriptor. Some presets have no palette.

`GetParameters` supplies the revision required by `SetParameters` and `ResetDefaults`. In managed code, use the array length as the capacity and set the batch count to the actual number of input values. `ZP_S_OPERATION_PENDING` and `ZP_S_RECONNECT_REQUIRED` are successful HRESULTs with follow-up work for the host. [Effect selection, revisions and status](../docs/EffectControl.md)
