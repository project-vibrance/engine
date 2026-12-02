# Migration notes: 0.7.2-a to 0.1.0-b

These notes compare the engine's `0.7.2-20261121.0-a` tag with the current
`vibrance-engine` source, whose CMake project version is `0.1.0` and release
stage is beta (`b`). The source checkout does not contain an exact
`0.1.0-b` release tag; the full beta version is generated at build time as
`0.1.0-<UTC date>.<sequence>-b`. Treat this as a source-based migration
summary, not a guarantee about an independently published binary.

## Version and product names

| Item | 0.7.2-a | Current beta source | Migration |
|---|---|---|---|
| CMake project/package version | `0.7.2` | `0.1.0` | Update version constraints and any release tooling that compares SDK versions. This is a version reset, not a normal SemVer increment. |
| Release stage | Alpha (`a`) | Beta (`b`) | Beta is a later release stage, but the numeric version reset means version ordering alone may not express upgrade direction. |
| Full build identifier | `0.7.2-20261121.0-a` | `0.1.0-<UTC date>.0-b` | Read the installed manifest rather than assuming a fixed build-date suffix. |
| Engine display/package name | `vibranceUI` | `vibranceUI` | No display-name change. |
| CMake package and link target | `vibrance_engine`, `vibrance::engine` | `vibrance_engine`, `vibrance::engine` | No package or target rename. Keep using `find_package(vibrance_engine ...)` and link `vibrance::engine`. |
| Public include prefix | `<vibranceUI/...>` | `<vibranceUI/...>` | No include-root or namespace migration. |

For a new SDK install, use the current package version in the constraint:

```cmake
find_package(vibrance_engine 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE vibrance::engine)
```

If a build explicitly requests `vibrance_engine 0.7`, that constraint will not
match the `0.1` package. Update it deliberately; do not rely on CMake to treat
the reset as a newer version.

## Public API changes

Comparing the installed public headers between the tagged baseline and the
current source shows no broad rename of the SDK's public headers, namespaces,
or exported function names. Existing applications should not need a mechanical
`vibranceUI` symbol rename. The following additions and option changes are
notable:

### Added functions and types

- `AudioSpectrumBandEnvelope` and `AudioSpectrumEnvelopeOptions`, plus the
  `AudioSpectrumProcessor(AudioSpectrumOptions, AudioSpectrumEnvelopeOptions,
  ...)` constructor, allow per-band envelope configuration.
- `GlobalMediaSession::player_gain()` exposes the active player's gain.
- `AudioLoopbackCapture::set_target_process_id(processId, application)` adds
  an application-name form of process-tree capture selection.
- `ui_update_notification_options_hover()` updates the notification card's
  options affordance.
- `ui_dropdown_context_menu_options()` provides dropdown-specific context-menu
  options.
- `set_glfw_application_identity()` and
  `set_glfw_pointer_position_query()` are new GLFW integration functions. The
  former is guarded for non-Apple Unix and sets the desktop identity/icon; the
  latter lets an integration supply pointer coordinates.

The added declarations are in `audio/spectrum.h`, `media/session.h`,
`audio/loopback_capture.h`, `notifications/card.h`, `ui/context_menu.h`,
`glfw/application_identity.h` and `glfw/pointer_position.h`, respectively.
See the [API reference](api-reference.md) for the complete current public
header list.

### Changed defaults and behaviour

- `GlfwPanelWindowTrafficLightOptions::outlineColor` now defaults to empty and
  `outlineWidth` to `0.65f`. The panel can then choose the standard traffic
  light outline automatically. Set both explicitly if you depend on the
  previous transparent, zero-width outline.
- `GlfwPanelWindowHostOptions` and `GlfwWindowCreateInfo` now have
  `desktopPopup`, for windows that need desktop-popup behaviour.
- Liquid Glass compositor-backed regions are no longer limited to the
  Windows path in `ui_apply_glass_material`; non-Windows integrations can use
  their configured desktop-compositor provider where implemented.
- Slider endpoint handling, visible-thumb geometry, RTL direction and
  notification options-hover visuals have been refined. These changes do not
  require new call sites, but may alter rendered or interaction details.
- Linux windowing now has X11 and Wayland integration, with Linux ARM64 build
  support in the current source. Linux desktop integrations and optional
  services depend on the SDK build configuration and the host desktop.

## Recommended upgrade steps

1. Install the SDK built from the `0.1` source line and update any CMake
   version constraint from `0.7` to `0.1`.
2. Keep the existing `vibrance_engine` package name, `vibrance::engine` target
   and `<vibranceUI/...>` include paths.
3. Rebuild the application and all code that consumes the SDK with the
   matching compiler, standard library and architecture. Do not mix headers
   from one SDK version with a shared library from another.
4. If you customise panel traffic-light outlines, set `outlineColor` and
   `outlineWidth` explicitly to preserve the old appearance.
5. Test window placement, input, Liquid Glass, media/audio integrations and
   notifications on every supported desktop platform. Availability varies
   with the SDK build and runtime environment.

The [API reference](api-reference.md) and [engine overview](../README.md)
describe the current contract. Public headers and the installed CMake package
remain the source of truth for exact signatures and backend availability.
