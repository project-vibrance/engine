// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <vibranceUI/export.h>
#include <filesystem>

namespace vibrance
{
#if defined(_WIN32)
inline constexpr wchar_t appmodule_library_environment[] = L"VIBRANCE_BOOTSTRAP_APPMODULE_LIBRARY";
inline constexpr wchar_t appmodule_launcher_environment[] = L"VIBRANCE_BOOTSTRAP_EXECUTABLE";

VIBRANCE_ENGINE_API bool set_appmodule_library(const std::filesystem::path& library);
#endif

VIBRANCE_ENGINE_API std::filesystem::path module_directory(const void* moduleAddress);
VIBRANCE_ENGINE_API bool relaunch_appmodule(int argc, char* argv[]);
}
