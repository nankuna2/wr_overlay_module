# wr_overlay_module

Android native overlay module with ARM64 and x86_64 build scripts.

## Clone

Clone with `git clone --recurse-submodules <repository-url>` to include Dear ImGui and And64InlineHook. For an existing clone, run `git submodule update --init --recursive`.

## Build on Windows

The PowerShell scripts currently expect Android NDK r27c at `C:\ndk\android-ndk-r27c`. Adjust `$ndkClang` in each script if your NDK is elsewhere.

- ARM64: `powershell -ExecutionPolicy Bypass -File .\build.ps1`
- x86_64: `powershell -ExecutionPolicy Bypass -File .\build_x64.ps1`

The existing `libwroverlay.so` and `libwroverlay_x64.so` binaries are included as supplied; they have not been rebuilt during upload.

## Dependencies

Third-party libraries are pinned as Git submodules. Their respective licenses remain in their directories.
