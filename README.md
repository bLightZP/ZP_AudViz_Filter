# ZP AudViz Filter

ZP AudViz is a Windows DirectShow filter that turns audio into a synchronized video visualization. It passes the original audio samples to the audio renderer. Supported PCM and floating-point formats drive the visuals directly. With unsupported audio formats, playback continues with a synthetic visualization.

[Host integration for C++, C, Delphi and .NET](interop/README.md) | [Native settings editor API](docs/Settings.md)

## Using the filter

Run `ZPAudViz_<version>.exe` to install the filter, its property page and effects. Setup defaults to `Program Files\ZP AudViz` and registers the filter for all users. On 64-bit Windows it registers both builds in the DirectShow Filters category as **ZP AudViz**. The filter is available for explicit selection in either architecture. Open the filter’s **Properties** in the host to select an effect, adjust its controls or change the resolution limit and frame rate. **Apply** saves the settings across tracks. Hosts can report the viewing area for live resizing. Under **Video output**, **Automatically lower resolution to maintain the frame rate** is enabled by default. When rendering consistently falls behind, the filter lowers the output resolution and gradually restores it as the load eases. [Automatic resolution](docs/Contract.md#automatic-resolution) [Viewport notification](docs/Contract.md#match-the-viewing-area)

DirectShow players include MPC-HC, MPC-BE and Zoom Player. To integrate the visualization, a host creates `CLSID_ZPAudViz` as an `IBaseFilter`, routes audio through the filter and connects its video output to a video renderer. The host controls graph construction and presentation. [Filter and pin contract](docs/Contract.md) · [Effect control API](docs/EffectControl.md) · [Delphi bindings](interop/delphi/README.md)

## Effects

- **Stereo Ribbon** is built into the filter. The installer includes 27 additional HLSL effects. Open **Properties → Manage effects → Add file** to add HLSL or MilkDrop scripts to the machine-wide library at `%ProgramData%\ZP AudViz Effects`. Use the move buttons to set the playback order, including the position of Stereo Ribbon. Both filter architectures and all Windows accounts share the library and its order. The filter compiles them in the background and caches the bytecode. [Effect library](docs/NativeLibrary.md) · [Creating effects](VizEffects/Creating%20effects.md)
- **projectM** adds MilkDrop preset support and ships with *Resonant Tide* and *Memories of Green*. Add additional .milk presets through **Manage effects**. [Plugin setup and requirements](plugins/projectM/README.md)

## Building on Windows

Install Visual Studio with the C++ desktop workload, CMake, Ninja and a Windows SDK that includes `fxc.exe`. The filter builds with MSVC and C++17. The overlay test also requires C++20 and Windows SDK headers for Windows Graphics Capture. The source archives for the optional projectM plugin are included in the checkout.

```powershell
.\Build.ps1 -Architecture all -Configuration Release -SkipTests
.\tools\Test-Headless.ps1 -Architecture all -Configuration Release
```

The build produces `out\x86-release\ZPAudViz.dll` and `out\x64-release\ZPAudViz.dll`, with effects and the matching projectM plugin alongside each DLL. The graphics tests use a D3D11-capable adapter. For the setup executable, install NSIS 3 and run the packaging script after building both architectures.

```powershell
.\installer\Build-Installer.ps1
```

The installer is written to `out\ZPAudViz_<version>.exe`. Run `BuildInstaller.bat` to rebuild both Release architectures and place the installer in the project root.

## Licensing

The filter is distributed under the Mozilla Public License 2.0. The projectM plugin, bundled presets and third-party components carry their own license notices. [Filter license](LICENSE) · [Plugin license](plugins/projectM/LICENSE) · [Preset licenses](plugins/projectM/Preset-Licenses.txt) · [Third-party notices](third_party/README.md)
