# ZP AudViz projectM plugin

The plugin ships two editable presets.

| Effect | What to look for | Host ID |
| --- | --- | --- |
| Resonant Tide | Two luminous coils trace the left and right waveforms. Bass opens the feedback pattern. | `0xD04D0001` |
| Memories of Green | An emerald crystal field turns slowly in silence. Bass bends the whole cross section and treble lights the fine edges. | `0x804861C1` |

## Install and select

Keep the Plugins/projectM directory beside the ZP AudViz filter DLL. The bundle has one shared presets directory and a DLL under x86 or x64 for each installed engine architecture. Select either preset through the existing effects menu. The filter remembers the selection across tracks. To add another preset, open **Properties → Manage effects → Add file** and select its .milk file. Both host architectures see the imported copy. The manager imports the preset file only. Choose presets that work without external texture packs. Filenames determine stable effect IDs. To update an imported preset, remove it and add the edited original again.

Hosts enumerate and select projectM presets through **IZPAudVizEffects**, family 9. Audio gain is parameter 1, from 0.25 to 2.0 with default 1.0. Each preset supplies its own colors and reports zero palettes. All three host quality selections currently use the negotiated video dimensions. The plugin requires a Windows OpenGL 3.3 driver. The filter discovers a preset when both the matching DLL and the preset are present. If initialization fails, the effects status reports the HRESULT and the current healthy effect continues.

## Timing and rendering

The analyzer downmixes decoded PCM and resamples it to 48 kHz. Each rendered frame receives up to 576 chronological stereo samples ending at its DirectShow presentation time. Silence remains silent. Missing or unsupported audio gets a low-amplitude synthetic waveform. projectM advances its equations on media time. The optional resize export keeps the active preset and media clock and transfers the previous warp image to the new feedback surface. A repeated timestamp at the same size reuses the last pixels, and a seek or new playback generation resets feedback and audio analysis.

The render thread uses a hidden WGL context, renders to an OpenGL framebuffer, flips it into a top-down BGRA image, and uploads it to the filter's existing D3D11 video target. The plugin opens no audio device. This first version uses GPU readback and upload. Renderer throughput and 4K frame rates require separate measurement.

## Build and redistribute

Use **Preset-Licenses.txt** as the installer's preset license screen. It lists each bundled filename, its credits and the complete applicable license terms. Ship it alongside the editable presets, DLLs, corresponding source and dependency notices.

The adapter, C interface, integration changes and Resonant Tide preset are released under LGPL-2.1-or-later. Memories of Green is an independently written MilkDrop port of Mårten Rånge’s CC0 fractal geometry. It uses the same underlying shader credited by MilkDrop 3’s “Another windows terminal shader”. The audio mapping, color and glow are original to this port, also under CC0. Attribution travels inside the preset. [Author’s shader source](https://github.com/mrange/windows-terminal-shader-gallery/blob/46c900b4820cadb2b46546f74f17ba20bf43b56e/gallery/memories-of-green/fragment-0.hlsl) · [Author’s license metadata](https://github.com/mrange/windows-terminal-shader-gallery/blob/46c900b4820cadb2b46546f74f17ba20bf43b56e/gallery/memories-of-green/metadata.json) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

The Windows DLL statically includes libprojectM 4.1.8 and GLEW 2.2.0. The accompanying source zip contains the original dependency archives and the patches for the media clock, output framebuffer, feedback preservation on resize and HLSL `tanh` intrinsic in cmake/MediaClock.cmake. The upstream archives retain their own notices. Additional license texts are in the notices directory of the built pack. The bundled SOIL2 ETC1 code is copyright 2009 Google Inc. and uses Apache-2.0. SOIL2 also includes third-party image decoders with notices in their source headers.

Extract projectM-source.zip into an empty directory. In an **x86** or **x64** Visual Studio Developer Command Prompt with CMake, Ninja and a Windows SDK, run the following from the extracted directory. Use a separate output directory for each architecture.

~~~cmd
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ZPAudVizProjectM
~~~

The resulting pack is under build/Plugins/projectM. Distribute the DLL, preset, notices, license and corresponding source zip together. The supplied builds use the static MSVC runtime. The standalone build requires no filter source or network downloads. PluginApi.h describes the versioned C entry point and ownership rules for replacement builds.

The parent filter checkout provides the silent projectm_sync and projectm_graph_sync tests. The latter compares timestamped video samples and verifies audio payloads through DirectShow. The separate projectm-mpc harness uses the installed MPC Video Renderer with an offscreen owner and an audio collector.

Upstream sources are the [projectM 4.1.8 release](https://github.com/projectM-visualizer/projectm/releases/tag/v4.1.8) and [GLEW 2.2.0 release](https://github.com/nigels-com/glew/releases/tag/glew-2.2.0).
