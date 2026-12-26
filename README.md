# vibranceUI

vibranceUI is a C++20 engine and installed SDK for retained UI, graphics,
windowing, audio, media and native desktop integration. Windows defaults to
DirectX 12 and supports Vulkan as an alternative. Linux uses Vulkan and macOS
uses Metal. Applications link to the installed `vibrance::engine` CMake target.

If you have an installed SDK, follow the [application quickstart](docs/applications.md#start-a-project) to run the starter or build a small app of your own.

| Task | Guide |
| --- | --- |
| Understand the source tree and ownership boundaries | [Architecture](docs/architecture.md) |
| Build, test and install an SDK | [Building](docs/building.md) |
| Package an application and its runtime files | [Applications](docs/applications.md#distribution) |
| Build an app hosted by Vibrance Bootstrap | [App modules](docs/appmodules.md) |
| Browse the public API headers and recommended entry points | [vibranceUI API reference](docs/api-reference.md) |
| Upgrade from engine 0.7.2-a to the 0.1.0 beta line | [Migration notes](docs/migration-0.7.2-a-to-0.1.0-b.md) |
| Use controls, panels, fonts, themes and the colour picker | [User interface](docs/user-interface.md) |
| Use Liquid Glass materials and controls | [Liquid Glass](docs/liquid-glass.md) |
| Check rendering and native feature support | [Platforms](docs/platforms.md) |
| Diagnose builds, rendering and deployment | [Diagnostics](docs/diagnostics.md) |

Configure local dependency paths using `envWindowsExample.cmake` or
`envUnixExample.cmake`, then build from this directory:

```bat
mingwBuild.bat Release all
```

```sh
./unixBuild.sh Release all
```

The Windows command builds x64 and ARM64 SDKs. On macOS, the Unix command builds
Apple Silicon and Intel SDKs. On Linux, it can build x86-64 and ARM64 SDKs when
the required cross-toolchain is available. Omit `all` to build for the host.
See the build guide for prerequisites, target-specific setup and installation
paths.

Linux builds support X11 and Wayland windowing and include platform integrations
for desktop presentation and services. The available behaviour depends on the
desktop session and the optional dependencies used to build the SDK; see
[Platforms](docs/platforms.md).

The source has three useful entry points: `CMakeLists.txt` orchestrates
dependency setup, `engine/CMakeLists.txt` assembles the SDK, and
`engine/include/vibranceUI/engine.h` provides the compatibility umbrella API.
Focused public headers are available under `engine/include/vibranceUI/`.

Developed by [59xa](https://github.com/59xa). Original engine code is licensed
under [Apache-2.0](LICENCE), with copyright and SPDX headers in source files,
shaders, tests, build scripts and starter code. The starter template includes
its own copy of the licence so it can be distributed separately.

Third-party code retains its upstream terms; see [NOTICE](NOTICE). Microsoft
Detours keeps its original notices, and the Liquid Glass optical shader
identifies both Apache-2.0 additions and MIT-licensed adapted portions. External
dependencies retain their own licences and attribution.

SDK installations include `LICENCE` and `NOTICE` under
`share/vibrance_engine`. Dependency notices installed by the build are under
`share/vibrance_engine/licences`.
