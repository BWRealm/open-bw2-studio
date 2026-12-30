# Build the desktop frontend

This optional configuration is for contributors who already have an authorized local copy of
OpenBW2StudioSDK 0.1.0. There is no automatic download. The default [source editor](../README.md)
has no SDK dependency.

1. Verify the archive using the checksum from the trusted distributor. Extract it outside the source tree.
2. Match the SDK's operating system, CPU architecture, C++ toolchain and runtime. Install SDL3 development files.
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
Ctrl/Cmd and 1–4. Save projects outside the installation. Treat all desktop outputs, headers, caches,
debug data and build logs as private. Never include them in public uploads, issue reports or PRs.
