<h1 align="center">Open BW2 Studio</h1>

<p align="center"><strong>Build a land, write its Challenge scripts and bring your own creature into the scene.</strong></p>

<p align="center">
  <a href="https://github.com/BWRealm/open-bw2-studio/actions/workflows/studio.yml"><img alt="Studio CI" src="https://github.com/BWRealm/open-bw2-studio/actions/workflows/studio.yml/badge.svg?branch=main"></a>
  <a href="LICENSE"><img alt="Studio source license" src="https://img.shields.io/badge/license-MIT-45c9ac"></a>
</p>

## Download Open BW2 Studio v0.3.0

**All four editors are included.** No SDK, compiler or GitHub account is required to run the desktop app.

| Platform | Portable ZIP | Requirements |
| --- | --- | --- |
| macOS on Apple silicon | [Download for Mac](https://github.com/BWRealm/open-bw2-studio/releases/download/v0.3.0/OpenBW2Studio-0.3.0-macOS-arm64.zip) | macOS 15+ with Metal. Ad hoc signed, without Apple notarization. |
| Windows x64 | [Download for Windows](https://github.com/BWRealm/open-bw2-studio/releases/download/v0.3.0/OpenBW2Studio-0.3.0-Windows-x64.zip) | Run `OpenBW2Studio.exe` directly. SDL3 and the C++ runtime are built in. |
| Linux x64 | [Download for Linux](https://github.com/BWRealm/open-bw2-studio/releases/download/v0.3.0/OpenBW2Studio-0.3.0-Linux-x64.zip) | Ubuntu 24.04 or compatible, with a Vulkan driver. |

Extract the ZIP to a fresh folder and launch **OpenBW2Studio**. Choose **Game folder** and select your installation
containing `Data` and `Scripts`. Switch editors with Ctrl/Cmd + 1–4. Try `examples/Sprig.bwcreature`
without an installation. Keep your projects separate from the game files.

See the [release notes and SHA-256 checksums](https://github.com/BWRealm/open-bw2-studio/releases/tag/v0.3.0).
Game files are not included. The desktop downloads contain compiled runtime components.

## What's new in 0.3.0

**Play a Challenge script on your map.** Open a land, switch to **Challenge** and place the caret
inside a script or select its block. Press **F7** to watch the camera, markers and screen transitions
in the right pane. Pause, restart or press **Shift + F7** to restore the editor view.

Try the [working example and controls](docs/desktop.md#play-a-script-on-the-map). Playback uses a fresh
state for one script. Commands that need a running mission stop the preview with an explanation.

## Recover Challenge projects

Lost the source for a land? In the desktop app, choose **Challenge → Open CHL** and select
**Black & White 2** or **Battle of the Gods**. Studio checks that rebuilding the project produces
the same bytes before opening it for editing. Browse one script at a time, then export a
[folder of editable scripts](docs/desktop.md#challenge-recovery). Keep the original CHL as a backup.
Compiled files do not preserve the original formatting or comments.

## Standalone source editor

The **standalone source editor** runs on Windows, macOS and Linux without a game installation,
a private SDK or a connected account. Start with a template or drop a UTF-8 source file into the editor.
Follow the highlighted script, jump between definitions, search the document and insert coordinates
from the bookmark panel. Use **Save As** to keep the original file intact.

This repository also contains the C++ interfaces for all four desktop workspaces.
Building the full app from source requires the private desktop SDK. The default source build
is the standalone script editor. Download a desktop ZIP above to use all four editors.

## Build the standalone editor

Install CMake 3.24+, Python 3.9+, Git, a C++20 toolchain and SDL3 development files (3.2 or newer).
On Windows use the static SDL3 target and the static MSVC runtime. The [CI setup](tools/ci_dependencies.py)
builds SDL 3.4.16 with `SDL_STATIC=ON`, `SDL_SHARED=OFF` and `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`.
Point `CMAKE_PREFIX_PATH` at that installation.
CMake fetches a checksum-pinned version of Dear ImGui. To build offline, provide a local copy of
Dear ImGui 1.92.5 with `-DFETCHCONTENT_SOURCE_DIR_IMGUI=/path/to/imgui`.

```sh
cmake -S . -B build/source -DCMAKE_BUILD_TYPE=Release
cmake --build build/source --config Release --parallel
ctest --test-dir build/source -C Release --output-on-failure
cmake --build build/source --config Release --target run_studio
```

Use `make test` and `make run` with Make. To create a portable archive run `make package`.
[CI](https://github.com/BWRealm/open-bw2-studio/actions/workflows/studio.yml) builds and tests the source editor on three platforms.
Extract the ZIP inside the artifact for your system. Linux requires SDL3. The Windows build includes SDL3 in the executable.
The macOS build is ad hoc signed and has no Apple notarization.

## Full desktop tour

The following preview shows the **full desktop release**. Land and Challenge share one workspace.
Drag a marker on the terrain to update coordinates in the script.

![Full Studio desktop with Land, Challenge, Models and Creatures](docs/media/studio-tour.gif)

| [Land](src/editors/land) | [Challenge](src/editors/challenge) |
| --- | --- |
| [![Terrain and map layers](docs/media/land.jpg)](docs/media/land.jpg) | [![Dragging a map marker beside the script](docs/media/challenge.jpg)](docs/media/challenge.jpg) |
| Sculpt terrain, paint layers and draw roads. | Place markers, build projects and debug scripts. |
| **[Models](src/editors/model)** | **[Creatures](src/editors/creature)** |
| [![Shrine with mesh controls](docs/media/models.jpg)](docs/media/models.jpg) | [![Tiger alignment and fur controls](docs/media/creatures.jpg)](docs/media/creatures.jpg) |
| Inspect materials, edit points and exchange geometry. | Import a rig, add motion clips and preview alignment. |

### Local desktop builds

If you already have the matching precompiled SDK, use the [desktop build guide](docs/desktop.md).
Public CI only builds the standalone application.

## Contributing

Contributions are welcome. You can work on the source editor, test coverage, documentation or the desktop interface.
Please read [AGENTS.md](AGENTS.md) and the [PR template](.github/pull_request_template.md) first.

1. Reproduce the behavior with a failing test. Implement the smallest fix and refactor with tests passing.
2. Run `make test` and review the staged diff. Install optional Lefthook 2 checks with `make hooks`.
3. Perform a separate self-review before opening a PR. Record the base, findings, fixes, test results and untested environments.

## License

The [MIT license](LICENSE) applies to original Studio source. It does not cover the private SDK, engine,
compiled engine components, third-party dependencies or game content depicted in the previews. Supply your own game files for desktop use.
