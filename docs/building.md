# Building the SDK

Build one SDK per operating system and architecture. Applications use that
installed SDK with a matching C++ toolchain. CMake 3.28 or newer and C++20 are
required. Dependency downloads are supplied by the developer; `.env.cmake` records
local paths and is not part of the distributed SDK.

## Dependencies

Copy `envWindowsExample.cmake` on Windows or `envUnixExample.cmake` on Unix
to `.env.cmake` at the repository root. Edit the dependency paths for your
machine. Set source-tree paths for dependencies that must be rebuilt for
multiple architectures. If you have an installed SDK already, go straight to
the [application quickstart](applications.md#start-a-project).

| Dependency | Configuration | Purpose |
| --- | --- | --- |
| GLFW | `GLFW_PATH`; architecture overrides where needed | Windows, input and monitors |
| GLM | `GLM_PATH` or system discovery | Public maths types |
| EnTT | `ENTT_PATH` or system discovery | Scene registry |
| stb | `STB_PATH` or system discovery | Image decoding and resizing, including `stb_image_resize2.h` |
| HarfBuzz | `HARFBUZZ_PATH` or a system package on Linux and other non-macOS Unix targets | Text shaping |
| FreeType | `FREETYPE_PATH` or system discovery | Font rasterisation |
| Vulkan SDK | `VULKAN_SDK_PATH`, SDK environment or system packages | Vulkan headers and loader |
| DXC | `VIBRANCE_DXC`, `PATH` or the Vulkan SDK binaries | Required for Windows. Compiles HLSL to DXIL and SPIR-V |
| Vulkan Memory Allocator | `VMA_PATH` or system discovery | Vulkan resource allocation |
| Metal-cpp | `METAL_CPP_PATH` or `~/dev/metal-cpp` | Metal builds, with Metal 3 headers |
| MediaRemote adapter | `MEDIAREMOTE_ADAPTER_ROOT` | macOS media-session companion |
| NanoSVG | `NANOSVG_PATH` or system discovery on non-macOS Unix targets | Optional SVG rasterisation |
| simdjson | `SIMDJSON_PATH` or a system package on non-macOS Unix targets | Required for Lottie and used by optional fastgltf support |
| fastgltf | `GLTF_PATH` | Optional hosted glTF support |
| SoLoud | `SOLOUD_PATH` | Optional audio backend |
| Static FFmpeg SDK | `FFMPEG_PATH` and architecture overrides | Optional video decoding |

The root `cmake/dependencies` modules validate paths and decide which optional
features are available. Configuration output reports the result. The installed SDK
includes the dependency headers used by its public API. When the engine links to a
shared system library, that library must also be available at runtime.

## Windows

Use a UCRT LLVM-MinGW installation when building ARM64. Set `LLVM_MINGW_PATH` and,
where required by your local setup, `MINGW_PATH`. Build downstream projects
with a compatible toolchain for the SDK's target architecture.

The native Windows Composition and WinRT companions are built with MSVC. Install
the x64 C++ tools and the ARM64 tools when targeting ARM64. The Composition module
looks for the configured Windows SDK generation through the installed kits or a
local SDK cache. Paths are local build inputs, not part of the installed SDK.

```bat
mingwBuild.bat Release x64
mingwBuild.bat Release arm64
mingwBuild.bat Release all
```

| Target | Build directory | Default SDK directory |
| --- | --- | --- |
| x64 | `build/windows-x64/Release` | `install/windows-x64` |
| ARM64 | `build/windows-arm64/Release` | `install/windows-arm64` |

The long form is `mingwBuild.bat Release <prefix> <architecture>`. A single target
uses the supplied prefix directly. `all` adds `windows-x64` and `windows-arm64`
under that prefix. `Debug` selects the corresponding configuration directories.

For ARM64, `GLFW_ARM64_PATH` and `FREETYPE_ARM64_PATH` can select matching source
or installed dependencies. Video is disabled for that target unless
`FFMPEG_ARM64_PATH` supplies its matching static SDK.

## macOS

Use Apple's command-line build tools and Metal-cpp with Metal 3 headers. The
Xcode Metal toolchain enables offline library compilation. The engine can also
compile the bundled MSL at runtime. Set `VIBRANCE_METAL_OFFLINE_SHADERS=OFF`
for a runtime-compiled build. The deployment target is macOS 13 or later. Native AppKit Liquid
Glass has its own newer operating-system requirement; see [Platforms](platforms.md).
Vulkan and MoltenVK are not required for a Metal engine build.

```sh
./unixBuild.sh Release '' native
./unixBuild.sh Release '' silicon
./unixBuild.sh Release '' intel
./unixBuild.sh Release '' all
```

The default SDK prefixes are `install/macos-silicon` and `install/macos-intel`.
`all` builds both SDKs. Use dependency source trees or
architecture-specific installations. `GLFW_SILICON_PATH`, `GLFW_INTEL_PATH`,
`FREETYPE_SILICON_PATH`, `FREETYPE_INTEL_PATH`, `FFMPEG_SILICON_PATH` and
`FFMPEG_INTEL_PATH` override shared paths for the selected target.
CMake path expressions use `$ENV{HOME}`; shell `~` is not expanded in a CMake value.

## Linux

Install a C++20 compiler, CMake, a build tool such as Ninja or Make, and
`pkg-config`. Install development headers and libraries for GLM, FreeType,
HarfBuzz, simdjson and Vulkan. With a host DXC, the build compiles HLSL to
SPIR-V. It uses the bundled SPIR-V when DXC is unavailable. Provide
GLFW, EnTT, stb and Vulkan Memory Allocator from your distribution or from
source. Package names vary by distribution.

Copy `envUnixExample.cmake` to `.env.cmake` and set the paths for any
dependencies you supply from source. For example, set `ENTT_PATH` to the EnTT
checkout. When using a standalone Vulkan SDK, set `VULKAN_SDK_PATH` to the
SDK directory for the target architecture containing `include`, `lib` and
`bin`.

| Integration | Dependencies |
| --- | --- |
| MPRIS, system tray and desktop portals | GLib and GIO |
| Album artwork from HTTP(S) URLs | libcurl |
| Media probing and codec detection | FFmpeg libraries |
| Audio capture | PulseAudio client library |
| Desktop credential storage | libsecret |
| X11 fullscreen detection and window shaping | XCB, Xext and Xrandr |
| Wayland desktop effects | Wayland client library, Wayland protocols and `wayland-scanner` |
| PNG clipboard output and SVG support | stb_image_write and NanoSVG, respectively |

Linux builds download the pinned GLFW 3.4 source and package the patched
library with the SDK. The patches provide Wayland overlay placement and
panel dragging, and per-pixel transparency on X11 and XWayland. Set
`GLFW_PATH` to a local GLFW 3.4 source tree for offline builds.
`VIBRANCE_USE_SYSTEM_GLFW=ON` selects the installed GLFW when no source path
is configured.

The source build uses the development files for its enabled backends.
Install Xcursor, Xi, Xinerama, Xrandr and Xext for X11, and the Wayland
client, cursor and EGL headers, xkbcommon and `wayland-scanner` for Wayland.

### Native builds

Run the native Release build from the engine checkout.

```sh
./unixBuild.sh Release
```

| Target | Build directory | Default SDK directory |
| --- | --- | --- |
| x86-64 | `build/x86_64/Release` | `install/linux-x86_64` |
| ARM64 | `build/aarch64/Release` | `install/linux-aarch64` |

Run `ctest --test-dir build/x86_64/Release --output-on-failure` on x86-64, or use
`build/aarch64/Release` on ARM64. The SDK has its CMake package under
`lib/cmake/vibrance_engine`. Pass an install prefix as the second argument to
choose a different destination. Upgrading from an older x86-64 layout creates
a fresh architecture-specific build directory. Reapply any local CMake
settings from the previous build when configuring it.

### First ARM64 build on x86-64 Linux

Provide a CMake toolchain file for a compiler that runs on x86-64 and targets
ARM64 Linux, plus an ARM64 sysroot with the development libraries and headers
listed above. Choose a target sysroot that matches your intended runtime
baseline. Build tools such as DXC and `wayland-scanner` run on the host.

For example, with an ARM64 GCC cross-compiler on `PATH`, use the following as
a starting point. Adjust the compiler names, sysroot and pkg-config directories
to match your toolchain. [CMake toolchains](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html#cross-compiling-for-linux)

```cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_SYSROOT "/path/to/arm64-sysroot")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CMAKE_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR} "${CMAKE_SYSROOT}/usr/lib/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")
```

Set the paths to source dependencies in `.env.cmake`. For example, set
`SOLOUD_PATH` to the SoLoud checkout used for both architectures.

Build both SDKs from the engine checkout. The native build uses the host
compiler, and the ARM64 build uses the selected toolchain. On a fresh ARM64
build tree, the script discovers `~/dev/vibrance-arm64/toolchain.cmake` on an
x86-64 host. If the directory is absent, it can unpack a compatible kit from
`~/vibrance-arm64.tar.gz`. Use `VIBRANCE_ARM64_TOOLCHAIN_ROOT` or
`VIBRANCE_ARM64_TOOLCHAIN_ARCHIVE` to select another location.

With a saved kit, run `./unixBuild.sh Release all`. To select a custom
toolchain for the first configure, supply its path explicitly.

```sh
CMAKE_TOOLCHAIN_FILE=/path/to/arm64-toolchain.cmake ./unixBuild.sh Release all
```

CMake saves the toolchain path in `build/aarch64/Release/CMakeCache.txt`.
Subsequent builds reuse a valid cache. When a replacement toolchain is
available, the script moves an incompatible build tree aside before
configuring a fresh one.

For an ARM64-only build on x86-64, set `VIBRANCE_LINUX_ARCH=aarch64`, supply the
same toolchain file and run `./unixBuild.sh Release`. For a custom SDK base,
use `./unixBuild.sh Release /path/to/sdk all`. The SDKs are installed under
`/path/to/sdk/linux-x86_64` and `/path/to/sdk/linux-aarch64`. The [KWin Liquid
Glass effect](liquid-glass.md#linux-desktop-backdrop) builds for the host
architecture when the matching development packages are available.

For desktop integrations, see the [native feature table](platforms.md#native-services).

## Cleaning and packaging

Run `./unixBuild.sh clean` on Unix or macOS, or `mingwBuild.bat clean` on
Windows, to remove this checkout's `build/` and `install/` trees.
Append `--dist` to also remove `dist/`.

Append `package` to an engine build to archive the installed SDK for each
selected target. Use `all` to build and package both architectures supported
by the host platform.

```sh
./unixBuild.sh Release all package
```

```bat
mingwBuild.bat Release all package
```

Archives are written to `dist/sdk/release/` or `dist/sdk/debug/` with the
name `vibranceUI-version-date.revision-stage_platform`. For example, a Windows
x64 build might produce
`vibranceUI-0.1.0-20261202.0-b_windows-x64.zip`. The UTC date and revision come
from the engine build metadata. Windows uses ZIP, while Unix and macOS use
gzip-compressed tar archives. The archive root contains the SDK directories
(`bin`, `include`, `lib`, and `share`) directly; extract it and use the
extraction directory as the engine SDK prefix when building downstream
projects. The normal Linux build can also stage the KWin effect separately
for the host compositor.

## Direct CMake and tests

For an already configured build tree:

```sh
cmake --build build/windows-x64/Release --parallel 4
ctest --test-dir build/windows-x64/Release --output-on-failure
cmake --install build/windows-x64/Release
```

Use your platform's build path. The test command expects the test executables
from the default build. Set `BUILD_TESTING=OFF` when you only need the SDK.
The `vibrance_control_header_checks` target compiles each focused control header
independently. Renderer and native tests may need a desktop session, a suitable
GPU, validation tools or font/media fixtures. Some fixtures are discovered in
sibling application checkouts; an application checkout is not required to build
or consume the SDK itself. Inspect skips as well as failures when qualifying a
platform.

Useful options include `VIBRANCE_ENABLE_FFMPEG`,
`VIBRANCE_ENABLE_WIN32_COMPOSITION`, `VIBRANCE_ENABLE_WIN32_INTEROP`,
`VIBRANCE_STATIC_MINGW_RUNTIME`, `VIBRANCE_ENABLE_VULKAN_VALIDATION` and
`VIBRANCE_ENABLE_VULKAN_RENDERER_LOGGING`. Validation and detailed renderer logging
are diagnostic options; benchmark with them disabled.

## FFmpeg source build

`scripts/build_ffmpeg_windows.ps1` builds separate static SDKs from FFmpeg 8.1.2.
It accepts source, toolchain, NASM, installation and job-count arguments:

```powershell
.\scripts\build_ffmpeg_windows.ps1 -Architecture all `
    -SourceDir C:\dev\ffmpeg-8.1.2 -LlvmMingwRoot C:\llvm-mingw
```

The script checks the source version, archive architecture and configuration
flags, including disabled GPL, nonfree, shared and version-3 modes. It records
build evidence and the upstream licence text under `share/ffmpeg-build`.
The engine uses `avformat`, `avcodec`, `avutil`, `swscale` and `swresample` static
archives. A DLL import library does not provide that static configuration.
Custom archive dependencies can be supplied through `FFMPEG_EXTRA_LIBRARIES`.

## Installed layout

An SDK contains the shared library, public headers, CMake package, runtime
companions, release manifest, notices, application template and these guides.
The documentation entry point is `share/vibrance_engine/README.md`.
Applications receive compiled or bundled shaders through the engine SDK.

To refresh the architecture-independent Vulkan archive and generated Metal
sources after editing HLSL, run the following with DXC and SPIRV-Cross on
`PATH`. The generator also validates the SPIR-V when `spirv-val` is available.

```sh
python scripts/generate_shader_assets.py
```

Use `--target vulkan` or `--target metal` to regenerate one backend, and
`--check` to compare the output with the bundled assets. Metal and compiler-free
Vulkan builds verify the shared source digest before using bundled shaders.
