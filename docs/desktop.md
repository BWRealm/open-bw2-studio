# Build the desktop frontend

To use the four editors, download a [desktop ZIP](https://github.com/BWRealm/open-bw2-studio/releases/tag/v0.2.0).
The SDK is only needed when compiling the complete app yourself.

This optional configuration is for contributors who already have an authorized local copy of
OpenBW2StudioSDK 0.2.0. There is no automatic download. The default [source editor](../README.md)
has no SDK dependency.

1. Verify the archive using the checksum from the trusted distributor. Extract it outside the source tree.
2. Match the SDK's operating system, CPU architecture, C++ toolchain and runtime. Install SDL3 development files.
   For Windows x64 use SDL3 built as a static library with the MSVC Release runtime (`/MT`).
   See the [build instructions](../README.md) for the CMake options.
3. Review the exact source revision, including build scripts, before exposing a private SDK to it.
   Use an isolated, private build directory and a Release configuration.

```sh
cmake -S . -B /private/build -DCMAKE_BUILD_TYPE=Release -DSTUDIO_SDK_ROOT=/private/desktop-sdk
cmake --build /private/build --config Release --parallel
ctest --test-dir /private/build -C Release --output-on-failure
cmake --build /private/build --config Release --target run_studio
```

Point `STUDIO_SDK_ROOT` at the extracted directory containing `lib/cmake/OpenBW2StudioSDK`.
The [application](../app) owns navigation and window lifetime. The [editors](../src/editors)
link with the imported `OpenBW2StudioSDK::Desktop` target.

Open **Game folder** and select an installation containing `Data` and `Scripts`. Switch workspaces with
Ctrl/Cmd and 1–4. Save projects outside the installation. Keep local desktop outputs, SDK headers, caches, debug data and build logs private.
Only the reviewed application packages and their checksums belong in the public release.

## Map orientation and fields

The map, navigator and Play view now match the game's left and right directions.
Existing lands and Challenge coordinates need no conversion. Cropland previews keep their
original model size when a field has a larger planting radius. Moving a field preserves
its planting settings. The preview does not simulate crop growth.

## Challenge recovery

The v0.2.0 desktop app includes **Challenge → Open CHL**. Choose the game that
created the file, **Black & White 2** or **Battle of the Gods**. Studio opens an editable tab after
checking that an unchanged rebuild matches every byte of the input. **Inspect bytecode only**
opens the existing viewer.

Use **Scripts** to navigate, **Save copy** to keep the recovered project, **F9** to build and
**Export CHL** to write a new file. **Open source** and drag and drop accept saved `.challenge`
files. These use Studio's source syntax. Original formatting and comments are lost during compilation.
Keep game files and recovered text private.

The file and script selectors focus on part of the project. **Full project** includes the declarations.
**Open CHL → Export source folder...** saves separate TXT files and a **Project.challenge** index.
Keep them together and open the index or choose **Open CHL → Open source folder...**.
**F9** still builds every script. Known enum arguments use the selected game's names.
Dialogue names are resolved from the selected installation when available. Ambiguous values stay numeric.

For offline folder conversion, choose new output paths.

```sh
OpenBW2Studio challenge --decompile-folder bw2 Island.chl Island-sources
OpenBW2Studio challenge --compile-folder Island-sources Rebuilt.chl
```
