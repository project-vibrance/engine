# vibranceUI API reference

This page is the application-developer index for the installed C++20
`vibranceUI` SDK. The SDK's public API is declared in the installed
`<vibranceUI/...>` headers. Include the narrowest header that provides the
feature you need; `<vibranceUI/engine.h>` is a convenient umbrella for the
usual window, engine, UI, media, audio and localisation APIs.

The header catalogue below is exhaustive for the current SDK checkout. It
includes low-level renderer and platform headers as well as the recommended
application-facing API. It does not duplicate every C++ signature: the
declaration in each installed header is authoritative for overloads,
parameter types, defaults and platform guards. Use the guides linked here for
examples and behavioural notes.

## Set up an application

Link the installed SDK rather than adding the engine source tree to an
application:

```cmake
find_package(vibrance_engine 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE vibrance::engine)
```

```cpp
#include <vibranceUI/engine.h>
```

For installation, runtime libraries, assets and a complete starter project,
see the [Applications guide](applications.md).

## Recommended entry points

| What you are building | Main types and functions | Reference |
|---|---|---|
| A conventional single-window app | `UiWindow`, `UiWindowOptions`, `UiWindowContext`; provide the `build` callback and call `run()` | [Applications](applications.md) |
| Multiple or specially placed windows | `GlfwWindowHost`, `GlfwWindowHostOptions`; use `open()`, `window()`, `engine()` and `close()` | [Applications](applications.md#services) |
| A retained UI on an existing window | `GlfwUiSurface`, `GlfwUiSurfaceOptions`; configure `build`, `update`, input callbacks, then call `attach()` and `tick()` | [Applications](applications.md#first-window) |
| A reusable borderless panel | `GlfwPanelWindow`, `GlfwPanelWindowHost`, and their option/context types | [Applications](applications.md#services) |
| Constructing UI | `UiBuilder` factories such as `block()`, `text()` and `media()`; chain `place()` calls using `UiPlacement` | [User interface](user-interface.md) |
| Updating scene content | `Renderer2DScene` creation, playback, transition and `mark_dirty()` methods; edit components through its EnTT registry | [Public-header catalogue](#complete-public-header-catalogue) |
| 2D particles | `ParticleSystem2D`, `create_particle_layer_2d()`, and `sync_particle_layer_2d()` | [2D particles](particles.md) |
| Standard controls and surfaces | `ui_create_*` factories and the control/surface option and handle types | [User interface](user-interface.md) |
| Pages and navigation history | `UiPageStackHandle`, `ui_create_page_stack()` and the navigation-history controls | [User interface](user-interface.md#control-headers) |
| Themes, fonts, localisation and overrides | `ui_*` resource/theme loaders and `Localisation` | [User interface](user-interface.md#fonts-and-localisation) |
| Images, animation and video | `Engine::load_media_2d()`, `Media2DLoadOptions`, `Media2DHandle`, and scene media controls | [Applications](applications.md#services) |
| Audio playback and spectrum analysis | `AudioEngine`, `AudioSpectrumProcessor`, and optional loopback capture | [Applications](applications.md#services) |
| OS media sessions and notifications | `GlobalMediaSession`, `SystemNotificationProvider` and notification-card helpers | [Applications](applications.md#services) |
| Display targeting | `DisplayTargetTracker`, `resolve_display_targets()` and placement helpers | [Applications](applications.md#services) |
| Logging and runtime identity | `Logger` and `vibrance_engine_manifest()` | [Applications](applications.md#services) |

### Common UI construction and update functions

`UiBuilder` is the preferred starting point for ordinary interface code. Its
factories return EnTT entity handles. `UiPlacement` expresses logical
coordinates and parent/child layout without manually assembling the usual
transform and layout components:

```cpp
const entt::entity card = ui.block("#20242BEE", 18.0f);
ui.place(card)
    .inside(root)
    .at(UiAlignment::eCentre)
    .size(360.0f, 220.0f)
    .padding(20.0f)
    .layer(0);

const entt::entity title = ui.text("Welcome", fontAtlas, 24.0f);
ui.place(title).inside(card).at(UiAlignment::eTopLeft).offset(20.0f, 16.0f);
```

The fluent placement API includes `inside()`, `at()`, `size()`, `offset()`,
`fill()`, `grid()`, `layer()`, `padding()`, `corner_radius()` and `visible()`.
Use `ui_create_*` factories for reusable controls and surfaces; their returned
handles and components can be updated after construction.

`Renderer2DScene` owns the registry and provides higher-level operations such
as `create_shape()`, `create_text()`, `create_media()`, media playback
(`play_media()`, `pause_media()`, `seek_media()`), transitions and
`mark_dirty()`. After directly mutating a visible component, call the
appropriate dirty/dynamic method so cached rendering is invalidated correctly.
For interaction callbacks, record the requested change and apply structural
scene changes after input dispatch.

## Complete public-header catalogue

These are installed include paths, grouped by API area. Some headers expose
implementation-oriented integration points; the preferred application entry
points are identified above and in the related guides.

### Umbrella and audio

```text
<vibranceUI/engine.h>
<vibranceUI/export.h>
<vibranceUI/audio/audio.h>
<vibranceUI/audio/loopback_capture.h>
<vibranceUI/audio/spectrum.h>
```

`AudioEngine` loads, caches, plays and stops clips and voices. The spectrum
processor accepts caller-provided samples; loopback capture is a separate,
platform-dependent source. Check `available()` or the platform support
functions before relying on optional backends.

### Core services

```text
<vibranceUI/core/camera.h>
<vibranceUI/core/crash_diagnostics.h>
<vibranceUI/core/engine_manifest.h>
<vibranceUI/core/file.h>
<vibranceUI/core/liquid_glass_runtime.h>
<vibranceUI/core/logger.h>
<vibranceUI/core/path_utf8.h>
<vibranceUI/core/process.h>
<vibranceUI/core/runtime_log_storage.h>
<vibranceUI/core/secure_credential.h>
<vibranceUI/core/single_instance.h>
<vibranceUI/core/windows_diagnostics.h>
<vibranceUI/core/windows_diagnostic_paths.h>
```

### Display and placement

```text
<vibranceUI/display/display.h>
<vibranceUI/display/foreground.h>
<vibranceUI/display/panel_scaling.h>
<vibranceUI/display/placement.h>
<vibranceUI/display/preferences.h>
```

### Factories and GLFW windows

```text
<vibranceUI/factories/mesh_factory.h>
<vibranceUI/glfw/application_identity.h>
<vibranceUI/glfw/panel_window.h>
<vibranceUI/glfw/pointer_position.h>
<vibranceUI/glfw/ui_surface.h>
<vibranceUI/glfw/ui_window.h>
<vibranceUI/glfw/window.h>
```

`application_identity.h` is guarded for non-Apple Unix platforms.
`pointer_position.h` exposes an optional GLFW pointer-position query.
`window.h` provides lower-level window, monitor, placement and callback
helpers; prefer `UiWindow` or `GlfwWindowHost` for normal app setup.

### Graphics and localisation

```text
<vibranceUI/graphics/backdrop.h>
<vibranceUI/graphics/backend.h>
<vibranceUI/graphics/colour_palette.h>
<vibranceUI/graphics/liquid_glass_profile.h>
<vibranceUI/graphics/liquid_glass_refraction.h>
<vibranceUI/graphics/svg_colour_template.h>
<vibranceUI/localisation/localisation.h>
```

### Media and notifications

```text
<vibranceUI/media/artwork.h>
<vibranceUI/media/artwork_view.h>
<vibranceUI/media/media.h>
<vibranceUI/media/playback_quality.h>
<vibranceUI/media/presentation.h>
<vibranceUI/media/session.h>
<vibranceUI/notifications/card.h>
<vibranceUI/notifications/notifications.h>
<vibranceUI/notifications/provider.h>
<vibranceUI/notifications/stack_layout.h>
```

### Platform services

```text
<vibranceUI/platform/desktop_wallpaper.h>
<vibranceUI/platform/image_services.h>
<vibranceUI/platform/native_dialog.h>
<vibranceUI/platform/native_tray.h>
<vibranceUI/platform/win32_interop_abi.h>
```

`win32_interop_abi.h` is a low-level companion-DLL ABI, not a usual application
entry point. Prefer the portable service facades where available.

### Renderer

`renderer.h` is the application entry point. Shared renderer headers live in
`common`, with backend-specific headers in `vulkan` and `metal`. The SDK
provides forwarding headers for the former include paths.

```text
<vibranceUI/particles/particles2d.h>
<vibranceUI/renderer/renderer.h>

<vibranceUI/renderer/common/content_size.h>
<vibranceUI/renderer/common/deferred_media_loader.h>
<vibranceUI/renderer/common/dispatch_bounds.h>
<vibranceUI/renderer/common/font_atlas.h>
<vibranceUI/renderer/common/font_file.h>
<vibranceUI/renderer/common/media2d.h>
<vibranceUI/renderer/common/particle_layer2d.h>
<vibranceUI/renderer/common/present_mode.h>
<vibranceUI/renderer/common/render_types.h>
<vibranceUI/renderer/common/renderer2d_components.h>
<vibranceUI/renderer/common/viewport_fade.h>

<vibranceUI/renderer/vulkan/buffer.h>
<vibranceUI/renderer/vulkan/command.h>
<vibranceUI/renderer/vulkan/descriptors.h>
<vibranceUI/renderer/vulkan/device.h>
<vibranceUI/renderer/vulkan/frame.h>
<vibranceUI/renderer/vulkan/image.h>
<vibranceUI/renderer/vulkan/instance.h>
<vibranceUI/renderer/vulkan/renderer2d.h>
<vibranceUI/renderer/vulkan/renderer3d.h>
<vibranceUI/renderer/vulkan/shader.h>
<vibranceUI/renderer/vulkan/swapchain.h>
<vibranceUI/renderer/vulkan/synchronisation.h>

<vibranceUI/renderer/metal/capabilities.h>
<vibranceUI/renderer/metal/resources.h>
```

Most application code should use `Engine`, `Renderer2DScene` and `UiBuilder`
instead of recording renderer commands or managing GPU resources directly.
The renderer and Metal resource headers exist for specialised integrations
and engine work.

### Time and user interface

```text
<vibranceUI/time/countdown_timer.h>
<vibranceUI/ui/animated_text_view.h>
<vibranceUI/ui/builder.h>
<vibranceUI/ui/colour_palette_panel.h>
<vibranceUI/ui/components.h>
<vibranceUI/ui/content_sizing.h>
<vibranceUI/ui/context_menu.h>
<vibranceUI/ui/controls.h>
<vibranceUI/ui/control_appearance.h>
<vibranceUI/ui/dialog_controls.h>
<vibranceUI/ui/glass.h>
<vibranceUI/ui/input.h>
<vibranceUI/ui/interactions.h>
<vibranceUI/ui/layout.h>
<vibranceUI/ui/layout_direction.h>
<vibranceUI/ui/liquid_controls.h>
<vibranceUI/ui/modal_lifecycle.h>
<vibranceUI/ui/page_stack.h>
<vibranceUI/ui/resources.h>
<vibranceUI/ui/resource_loading.h>
<vibranceUI/ui/stack_layout.h>
<vibranceUI/ui/styles.h>
<vibranceUI/ui/surfaces.h>
<vibranceUI/ui/surface_paint.h>
<vibranceUI/ui/text.h>
<vibranceUI/ui/text_block.h>
<vibranceUI/ui/text_editing.h>
<vibranceUI/ui/text_input_interactions.h>
<vibranceUI/ui/text_input_layout.h>
<vibranceUI/ui/theme_bindings.h>
<vibranceUI/ui/visuals.h>
<vibranceUI/ui/controls/buttons.h>
<vibranceUI/ui/controls/common.h>
<vibranceUI/ui/controls/dropdowns.h>
<vibranceUI/ui/controls/icons.h>
<vibranceUI/ui/controls/navigation.h>
<vibranceUI/ui/controls/navigation_history.h>
<vibranceUI/ui/controls/progress.h>
<vibranceUI/ui/controls/scrolling.h>
<vibranceUI/ui/controls/search.h>
<vibranceUI/ui/controls/selection.h>
<vibranceUI/ui/controls/shell.h>
<vibranceUI/ui/controls/sliders.h>
<vibranceUI/ui/controls/switches.h>
<vibranceUI/ui/controls/theme_preview.h>
```

The control headers provide creation functions and option/handle types for
buttons, dropdowns, navigation, progress, scrolling, search, selection,
sliders, switches and theme previews. `input.h`, `interactions.h` and the
text-editing headers provide the lower-level components and helpers used to
customise their behaviour.

## Optional and platform-dependent APIs

Header presence does not guarantee that an optional backend is available in
every SDK build or on every operating system. This particularly applies to
audio playback and loopback capture, video decoding, hosted 3D models, native
notifications, tray integration, Liquid Glass providers and system media
sessions. Use each API's `available()` or `platform_supported()` query where
provided, and consult [Platforms](platforms.md).

## Further reading

- [Engine overview](../README.md)
- [Applications](applications.md)
- [User interface](user-interface.md)
- [Platforms](platforms.md)
- [Building the SDK](building.md)
- [Engine architecture](architecture.md)
