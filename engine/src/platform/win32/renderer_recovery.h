// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string_view>

namespace vibrance::win32
{
bool using_vulkan_after_directx_failure() noexcept;
void record_directx_recovery(HWND window, std::string_view operation, std::string_view failure);
void show_renderer_recovery_dialogue();
}
