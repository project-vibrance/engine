# Applications

An application consumes an installed SDK. Its source tree contains its own UI,
assets, preferences and product behaviour. The installed CMake package supplies
the engine target and application helper.

## Start a project

You need CMake 3.28 or newer, a C++20 toolchain matching the SDK's architecture
and C++ ABI, and an interactive desktop with a supported graphics device. The
SDK prefix is the directory containing `include/vibranceUI`,
`lib/cmake/vibrance_engine` and `share/vibrance_engine`. If you have the engine
source checkout, [build and install the SDK](building.md) for your target first.

For a Windows x64 LLVM-MinGW SDK, substitute your local paths in the
PowerShell commands below.

```powershell
$sdk = 'C:\dev\vibrance-sdk'
$project = 'C:\dev\hello-vibrance'
$env:Path = 'C:\llvm-mingw\bin;' + $env:Path
& "$sdk\share\vibrance_engine\tools\create-vibrance-app.bat" $project $sdk Release
& "$project\install\bin\hello_vibrance.exe" --smoke-test
& "$project\build.bat" doctor
& "$project\build.bat" run
```

On Linux or macOS, use an SDK for the current architecture. For the default
macOS SDK, run `export MACOSX_DEPLOYMENT_TARGET=13.0` before configuring either
the starter or a new project. Match this value to your SDK's minimum if it was
built for a later release.

```sh
sdk=/path/to/sdk
project="$HOME/hello-vibrance"
bash "$sdk/share/vibrance_engine/tools/create-vibrance-app.sh" "$project" "$sdk" Release
"$project/install/bin/hello_vibrance" --smoke-test
"$project/install/bin/hello_vibrance"
```

For a cross-build, see [Build for another architecture](#build-for-another-architecture).

The generator creates the project in an empty directory and builds it into
`build/Release`. It installs the runnable app and its runtime files under
`install/bin`. The starter has three retained pages.

- **Controls** demonstrates buttons, switches, checkboxes, dropdowns, editable
  text, sliders and circular progress.
- **Graphics** demonstrates bundled SVG media, solid and scene Liquid Glass
  materials, independent blur/refraction, a colour picker and bounded media importing.
- **Services** demonstrates a countdown, optional sound playback, native folder
  actions, an explicit media-session query and platform support reporting.

Light/dark themes and English (`en_gb`)/German (`de_de`) locale switching retain
edited values through rebuilds. Original SVG, sound and dictionary assets and a
generated `README.md` explain the examples and the wider SDK APIs.

The starter uses `assets/fonts/Starter.ttf` when supplied or an installed system
font. `VIBRANCE_STARTER_FONT` selects another font path. The starter uses system
fonts in place and resolves its assets beside the executable.

Run the generated executable with `--smoke-test` to check runtime staging, assets,
fonts, callbacks, retained pages, materials, themes, the German dictionary,
resizing and the colour-picker window.
The check opens and closes a real window without playing sound or requesting
native provider access. It requires a working graphical session.

Start with `src/starter.cpp` in the generated project. The `build_controls`,
`build_graphics` and `build_services` methods implement the respective pages.
Add further sources to the `SOURCES` list in `CMakeLists.txt`.

On Windows x64, `build.bat doctor` checks the SDK and toolchain.
`build.bat build` configures the Release preset and installs the result under
`install/bin`. `build.bat run` also launches it. The wrapper reuses the
generator's SDK selection. In a fresh checkout use
`build.bat run "C:\dev\vibrance-sdk"` or set `VIBRANCE_ENGINE_ROOT`.

Use `mingwBuild.bat Debug <SDK>` for Windows Debug builds and
`./unixBuild.sh Release <SDK>` on macOS or Linux.

## First window

For a smaller standalone project, create `CMakeLists.txt` and `src/main.cpp` in
a new directory. Use the [app module guide](appmodules.md) when you want
Vibrance Bootstrap to host your application.

```cmake
cmake_minimum_required(VERSION 3.28)
project(hello LANGUAGES CXX)
find_package(vibrance_engine 0.1 CONFIG REQUIRED)
vibrance_add_application(hello SOURCES src/main.cpp)
```

`vibrance_add_application` sets C++20, links `vibrance::engine`, refreshes runtime
companions and sets installation and search-path rules. Add `ASSETS assets`
when your project has an `assets/` directory. The helper copies that directory
beside the executable.

```cpp
#include <vibranceUI/engine.h>
#include <utility>

int main()
{
    UiWindowOptions options;
    options.title = "Hello";
    options.size = { 720, 480 };
    options.contentMargin = { 24, 24, 24, 24 };
    options.transparentFramebuffer = false;
    options.showTitle = false;
    options.build = [](UiWindowContext& view) {
        view.block("#11141AFF").fill().layer(0);
        const auto card = view.block("#202938FF", 20)
            .at(UiAlignment::eCentre).size(420, 180).layer(1).entity();
        view.block("#7C5CFCFF", 4).inside(card)
            .at(UiAlignment::eCentre).size(180, 8).layer(2);
    };
    return UiWindow(std::move(options)).run();
}
```

Configure and build from the directory containing that `CMakeLists.txt`.
Reuse the Windows toolchain setup and `$sdk` value above.

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$sdk"
cmake --build build --parallel
cmake --install build --prefix install
& .\install\bin\hello.exe
```

On Linux or macOS, reuse the `$sdk` shell variable.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$sdk"
cmake --build build --parallel
cmake --install build --prefix install
./install/bin/hello
```

You should see a dark window with a purple bar in the centre. Close it using
the window controls or Escape. This example needs no assets or font files.
See [common failures](diagnostics.md#common-failures) if CMake rejects the SDK
or the window fails to open.

`UiWindow` owns the native window, renderer, input routing, event polling and
resize/rebuild behaviour. Its context provides the builder, font atlas,
localisation and content root. `view.block`, `view.text` and `view.media` create
content under that root; placement chains set parent, alignment, size and layer.

### Build for another architecture

To cross-build the complete starter, copy the contents of
`<SDK>/share/vibrance_engine/tools/templates/vibrance-app` into an empty
project directory and configure CMake there for your target.

For Windows ARM64, select the ARM64 SDK and use its installed toolchain file
in a fresh CMake build directory. These commands work from an x64 Windows
host with UCRT LLVM-MinGW.

```powershell
$sdk = 'C:\dev\vibrance-engine\install\windows-arm64'
$env:LLVM_MINGW_PATH = 'C:\llvm-mingw'
$env:Path = "$env:LLVM_MINGW_PATH\bin;" + $env:Path
$toolchain = "$sdk\share\vibrance_engine\toolchains\windows-arm64-llvm-mingw.cmake"
cmake -S . -B build-arm64 -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$sdk" "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
cmake --build build-arm64 --parallel
cmake --install build-arm64 --prefix install-arm64
```

Run that build on Windows ARM64. On macOS, use `-DCMAKE_OSX_ARCHITECTURES=arm64`
with the `macos-silicon` SDK, or `-DCMAKE_OSX_ARCHITECTURES=x86_64` with
`macos-intel`. Set `CMAKE_OSX_DEPLOYMENT_TARGET` to the SDK's minimum or later
when targeting an older macOS release. For Linux ARM64 cross-builds, reuse
the target toolchain and sysroot used for the SDK. See [Building the SDK](building.md)
for platform setup.

### Add a control

To give the window a counter, add a font you can distribute as
`assets/fonts/Starter.ttf` and add `ASSETS assets` to the CMake helper call.
Add `#include <string>` and `#include <vibranceUI/core/process.h>` to
`src/main.cpp`, then replace the `options.build` assignment with the example below.

```cpp
    int clicks = 0;
    options.fontPath = current_executable_path().parent_path() / "assets/fonts/Starter.ttf";
    options.build = [&clicks](UiWindowContext& view) {
        view.block("#11141AFF").fill().layer(0);
        const auto label = view.text("Clicks: " + std::to_string(clicks))
            .at(UiAlignment::eCentre).offset(0, -28).entity();

        auto button = ui_button_options_from_theme(ui_dark_theme(), true);
        button.onClick = [&clicks, &scene = view.ui.scene(), &font = view.fontAtlas, label]
            (const PointerInputEvent&) {
                set_text_entity(scene, font, label, "Clicks: " + std::to_string(++clicks));
            };
        const auto control = ui_create_text_button(view.ui, view.fontAtlas, "Add one",
            { 120, 36 }, 2, 0, std::move(button));
        view.ui.place(control.root).inside(view.root)
            .at(UiAlignment::eCentre).offset(0, 20).size(120, 36);
    };
```

`set_text_entity()` updates the label and invalidates its cached rendering.
The counter lives outside the scene, so resizing can rebuild the controls
while keeping its value. Each build callback must reacquire the entity IDs.
Capture the specific scene and font when installing callbacks. The
`UiWindowContext` itself is valid only during the build callback.

### Own the event loop

Use `UiWindow::run()` for one ordinary window. If your app manages services or
secondary panels, call `open()`, check its result, then call `tick()` while
`is_open()` is true. `UiWindow::tick()` pumps GLFW events for you. Tick any
secondary panels from the same loop and call `wait_glfw_events()` for a
positive interval from `Engine::idle_event_wait_seconds()`. Shorten that
interval when the app has a timer or background completion to process. Close
the windows before `terminate_glfw()`. See `StarterApplication::run()` in the
generated starter for a working loop.

Keep scene mutations and GPU uploads on the owning window thread. Queue
structural changes such as a page rebuild for after input dispatch. Entity
IDs belong to one scene, and media handles belong to the engine that
created them.

## Fonts, assets and localisation

Place application-owned resources in your assets directory. Set `options.fontPath`
before creating text, and use `view.fontAtlas` when constructing stock controls.
`fallbackFontPaths` and `emojiFontPaths` extend coverage. Applications choose
whether a locale-specific font becomes primary through `useLocalePrimaryFont`.
The [UI guide](user-interface.md#fonts-and-localisation) explains font inspection
and locale coverage.

Set `options.localisationDirectory` to your translation directory. Each locale
file is a flat UTF-8 JSON object, for example `en_gb.json`:

```json
{
  "home.greeting": "Hello from vibranceUI"
}
```

Use `Engine::set_shared_locale("en_gb")` to select the shared locale.
`ui_tr("home.greeting", "Hello")` describes a localised value.
`view.localisation.resolve(...)` produces a string; localisation-aware builder
overloads can retain the translation binding for subsequent locale changes.

Themes are supplied as `UiTheme` values. Theme documents, read-only templates,
metadata, save/reset/delete rules and directory layout are application policy.
The engine provides styling and retained recolouring rather than a product's
appearance-library schema.

## Services

Include the service header for the feature you use:

| Feature | API entry point |
| --- | --- |
| Secondary panel | `glfw/panel_window.h`: `GlfwPanelWindowHost` |
| Layout and controls | `ui/builder.h`, `ui/controls/*.h` |
| Media metadata and transport | `media/session.h`: `GlobalMediaSession` |
| Process audio and spectrum | `audio/loopback_capture.h`, `audio/spectrum.h` |
| Notifications | `notifications/provider.h`, `notifications/card.h` |
| Countdown | `time/countdown_timer.h` |
| Native dialogs and folders | `platform/native_dialog.h` |
| Clipboard and eyedropper | `platform/image_services.h` |
| Monitor wallpaper | `platform/desktop_wallpaper.h` |
| Logging and process services | `core/logger.h`, `core/process.h` |

Native features expose support/readiness or return unavailable results. Check
those results before exposing a feature. Provider snapshots and transport
capabilities describe what a source supports; applications decide how to present
state, retry commands or persist changes. See [Platforms](platforms.md).

### Load media and read playback

Use `Engine::load_media_2d(path, options)` for small local assets. Check
`Media2DHandle::valid()` before passing the handle to `view.media()`. Resolve
packaged assets against `current_executable_path().parent_path()` so they are
available when the app launches from a different working directory.

For larger or user-selected files, `DeferredMediaLoader` prepares media off
the UI thread and uploads in steps. Call `request(path, options)` to queue one
file, call `pump(engine)` from your UI loop, then call `request()` with the same
path and options to retrieve the completed result. Check `finished` and
`handle.valid()` for success. Call `cancel(&engine)` when replacing an
in-flight request. Call `clear(&engine)` before replacing the owning engine
so the loader drops its cached handles. Set the loader's resident budget and
`Media2DLoadOptions` for the formats and sizes your app accepts.

For system playback information, check `GlobalMediaSession::platform_supported()`
before creating a session. Keep one session per app and call `refresh()` at
a bounded interval from your UI loop. Read `snapshot()` after a refresh.
Use `serviceReady` and `sessionAvailable` to distinguish a usable provider
from an active player, and check flags such as `canSkipNext` before enabling
transport controls. The starter's Services page demonstrates an explicit
media-session query.

After opening a panel, call `panel->set_draw_during_window_move(true)` to
keep drawing during native window moves on Windows and macOS. These frames
invoke the panel's `beforeDraw` callback on the window thread. Pass `false`
to disable live drawing during moves.

## Distribution

Install the application using CMake's install step. Ship the engine and runtime
companions selected by the SDK helper, together with your assets and the relevant
notices. Windows x64 and ARM64 builds use their matching SDKs; macOS consumers
select one architecture per build. Keep the SDK's library layout and runtime
search-path rules when assembling a package.

The Windows Liquid Glass runtime has a protected deployment lifecycle separate
from an ordinary application window. Use the SDK's runtime helper integration
and inspect its status; see [Platforms](platforms.md#windows-liquid-glass).
