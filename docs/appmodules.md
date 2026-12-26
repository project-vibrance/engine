# Build a Vibrance app module

The installed engine SDK provides `vibrance_add_app_module` for compiling the
same C or C++ entry function as a standalone executable or a shared library.
Include `<vibranceUI/core/app_module.h>` and use `VIBRANCE_DEFINE_APPMODULE`
once. For an ordinary standalone UI application, use the
[application helper](applications.md#first-window).

```cpp
#include <cstdio>
#include <vibranceUI/core/app_module.h>

static int run_desk(int argc, char** argv)
{
    std::puts(argc > 1 ? argv[1] : "Desk started.");
    return 0;
}

VIBRANCE_DEFINE_APPMODULE(run_desk)
```

```cmake
cmake_minimum_required(VERSION 3.28)
project(Desk LANGUAGES CXX)

find_package(vibrance_engine 0.1 CONFIG REQUIRED)
vibrance_add_app_module(Desk MODE STANDALONE METADATA desk.manifest SOURCES desk.cpp)
vibrance_add_app_module(DeskModule MODE SHARED METADATA desk.manifest SOURCES desk.cpp)
```

Configure with `-DCMAKE_PREFIX_PATH=/path/to/engine-sdk`. The shared target
produces `DeskModule.vibrance.dll`, `DeskModule.vibrance.dylib` or
`DeskModule.vibrance.so`. Select it in the Vibrance app picker or pass its
absolute path to `Vibrance --appmodule`.

```sh
Vibrance --appmodule "/absolute/path/to/DeskModule.vibrance.so" -- "Hello from Desk"
```

Use the launcher executable and module suffix for your operating system. Keep
the `.appmodule` manifest beside the module and use a loader compatible with
the architecture of your build.

The SDK wrapper exports the `vibrance_appmodule_main_v1` C ABI. The entry runs
on the main thread and its return value becomes the process exit code. In
hosted mode, `argv[0]` identifies the launcher and any extra arguments follow
`--` in the launch command. Manage your own resources, event loop and teardown,
and keep exceptions and object ownership within your app. Link
`vibrance::engine` on your targets when you need its rendering or UI APIs.

For assets shipped beside a module, call `vibrance::module_directory()` from
`<vibranceUI/core/appmodule_context.h>` with the address of a static object
defined in your module. This resolves the module's directory even when
`argv[0]` identifies Bootstrap.

## Display a native view in the picker

A shared app module can add `VIBRANCE_DEFINE_APPMODULE_VIEW(mount)` alongside its
main entry. On Apply, the picker calls `mount` with a native parent on the UI
thread. `host->platform` identifies the parent as a Win32 `HWND`, an AppKit
`NSView*` or a GTK 3 `GtkBox*`. The picker embeds Win32 and AppKit views in its
window and displays GTK 3 views in a companion window.

Create a child view inside `host->parent`. Fill `view->context` and
`view->destroy`, then return `1`. Supply `view->resize` when the native parent
does not manage your layout automatically. The callback receives the drawable
width and height in the native toolkit's units. The picker calls `destroy`
before it replaces the view or closes. Release the child and any associated
work there. Keep the main entry for standalone launch and command-line use.

Return `0` to use the main entry and open the app's own windows. Return a
negative value for a mount failure and release any partially created view
before returning. Check the sizes of the host and view structures before using
their fields. The picker retains the native library for the lifetime of the
process.

## Metadata manifest

The build helper copies the supplied manifest beside either output under the
binary's full filename followed by `.appmodule`, such as
`DeskModule.vibrance.dll.appmodule`. For an install rule, use
`vibrance_install_app_metadata(DeskModule bin)` with the same destination
as the binary.

Use UTF-8 text with one `key=value` pair per line and a maximum size of 64 KiB.
Keys use lower-case ASCII letters. Whitespace around keys and values is
ignored. Each key may appear once. The manifest can include other fields, such
as `description` and `homepage`.

```text
schema=1
id=org.example.desk
name=Desk
author=Example Studio
version=1.0.0
created=2026-12-04
modified=2026-12-04
platforms=windows-x64,macos-silicon,linux-x86_64
incompatible=org.example.otherdesk
privacy=Desk stores its layout locally. It does not send that data to a service.
```

Use a stable ID consisting of lower-case ASCII letters, digits, dots and
hyphens. Supply all fields shown above. Use real `YYYY-MM-DD` dates, with
`modified` on or after `created`. List supported platform IDs separated by
commas. For the main release targets, those IDs are `windows-x64`,
`windows-arm64`, `macos-silicon`, `macos-intel`, `linux-x86_64` and
`linux-aarch64`.

List known conflicts by their app IDs in `incompatible`, or leave the
value empty when there are none. The launcher runs one app at a time. Use
`privacy` to explain the app's data access, storage and sharing, or give
the URL of its full privacy notice. Distribute the manifest with the executable
or library, including when hosting the artefacts on separate services.
