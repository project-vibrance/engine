# Build a Vibrance offering

The installed engine SDK provides `vibrance_add_offering` for compiling the
same C or C++ entry function as a standalone executable or a shared library.
Include `<vibranceUI/core/offering.h>` and use `VIBRANCE_DEFINE_OFFERING` once.

```cpp
#include <cstdio>
#include <vibranceUI/core/offering.h>

static int run_desk(int argc, char** argv)
{
    std::puts(argc > 1 ? argv[1] : "Desk started.");
    return 0;
}

VIBRANCE_DEFINE_OFFERING(run_desk)
```

```cmake
cmake_minimum_required(VERSION 3.28)
project(Desk LANGUAGES CXX)

find_package(vibrance_engine 0.1 CONFIG REQUIRED)
vibrance_add_offering(Desk MODE STANDALONE SOURCES desk.cpp)
vibrance_add_offering(DeskModule MODE SHARED SOURCES desk.cpp)
```

Configure with `-DCMAKE_PREFIX_PATH=/path/to/engine-sdk`. The shared target
produces `DeskModule.vibrance.dll`, `DeskModule.vibrance.dylib` or
`DeskModule.vibrance.so`. Pass its absolute path to `Vibrance --offering`.
Use the `BUNDLED` option in `MODE SHARED` when building the fixed-name offering
shipped beside an official launcher.

The SDK wrapper exports the `vibrance_offering_main_v1` C ABI. The entry runs
on the main thread and its return value becomes the process exit code. In
hosted mode, `argv[0]` identifies the launcher and any extra arguments follow
`--` in the launch command. Manage your own resources, event loop and teardown,
and keep exceptions and object ownership within your offering. Link
`vibrance::engine` on your targets when you need its rendering or UI APIs.
