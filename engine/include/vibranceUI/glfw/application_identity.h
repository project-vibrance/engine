// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(__unix__) && !defined(__APPLE__)
#include <vibranceUI/export.h>
#include <filesystem>
#include <string>

VIBRANCE_GLFW_API void set_glfw_application_identity(
    std::string desktopId, const std::filesystem::path& iconPath);
#endif
