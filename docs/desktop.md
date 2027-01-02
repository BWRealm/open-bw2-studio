# Build the desktop frontend

To use the four editors, download a [desktop ZIP](https://github.com/BWRealm/open-bw2-studio/releases/tag/v0.3.0).
The SDK is only needed when compiling the complete app yourself.

This optional configuration is for contributors who already have an authorized local copy of
OpenBW2StudioSDK 0.3.0. There is no automatic download. The default [source editor](../README.md)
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

## Display scale

**System default** follows the window's current monitor. On Windows with 150% display scaling, the
menus, fonts, editing controls and pointer targets use the same 150% scale. A Retina display already
uses logical points, so Studio accounts for pixel density once.

In the full app, **UI scale** in the top bar offers manual sizes from 100% to 300%. Studio remembers
your choice on this computer and limits the applied size to keep controls usable in small windows.
Choose **System default** to follow the monitor again. The Challenge font controls still adjust only the code.

## Start with an empty land

In **Land**, use the **Land** menu beside **Play** and choose **New land...**. No existing map is required.
Select **Empty land**, set **Ground (m)** and **Water (m)**, then **Choose location...**. The project starts
on a flat surface with no settlement, forest, buildings or characters. Its Challenge source is editable
and has no startup actions. **Starter land** keeps the existing town, forest and starter script.

To create the empty variant from the command line, run
`OpenBW2Studio map --new-land parent_folder Island 20 10 --empty`. Omit `--empty` for the starter layout.

## Map orientation and fields

The map, navigator and Play view now match the game's left and right directions.
Existing lands and Challenge coordinates need no conversion. Cropland previews keep their
original model size when a field has a larger planting radius. Moving a field preserves
its planting settings. The preview does not simulate crop growth.

## Play a script on the map

1. Open the matching land and switch to **Challenge**. Press **F6** if the map is hidden.
2. Open a source file or recover a project with **Open CHL**. Place the caret inside one
   `begin script` block or select it. A partial selection runs the whole enclosing script.
3. Choose **Play block** or press **F7**. Supply numeric parameters when prompted.
4. Watch the right pane. **Pause** freezes the clock, **Resume** continues and **Restart**
   starts over with the same arguments. The final frame stays visible. **Stop** or
   **Shift + F7** returns to the editor camera. Editing the source also ends playback.

Try this in an unsaved source tab on a suitable map. Adjust the coordinates to fit your terrain.

```text
begin script Lookout
    Spot = 0
start
    Spot = marker at {800,30,700}
    set camera position to {650,180,550}
    set camera focus to {Spot}
    move camera position to {950,150,550} time 4
    wait until camera ready
end script Lookout
```

The preview runs one script with fresh variables, timers and markers. It follows waits and branches,
camera position, focus, roll, lens, widescreen and fades. Pins show the script's temporary markers.
The status strip shows the script name, elapsed time, last command and source line when available.
Recovered line numbers refer to the original source recorded in the CHL.

There is no saved mission state, actor simulation, camera collision or audio. Commands that require
unavailable objects, another script or unsupported effects stop playback with a diagnostic.
The preview accepts up to 4 MiB of source and runs for up to five minutes. It never writes a
map or a CHL. **F9** still builds the full project.

## Challenge recovery

The desktop app includes **Challenge → Open CHL**. Choose the game that
created the file, **Black & White 2** or **Battle of the Gods**. Studio opens an editable tab after
checking that an unchanged rebuild matches every byte of the input. **Inspect bytecode only**
opens the existing viewer.

Studio opens the first script with commands after `start`. A script marked **(no commands)** can still
contain local declarations. **Next with code** skips empty bodies and wraps around to the first one
with commands. Adding commands updates the label. **Full project** keeps the selected definition in view.
The declarations at the top describe the scripts. Use **Go to scripts** to return to their bodies.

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
