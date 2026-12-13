// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <vibranceUI/glfw/window.h>
#include <span>

namespace vibrance::detail
{
const GlfwMonitorInfo* window_position_monitor(std::span<const GlfwMonitorInfo> monitors,
    const GlfwWindowPositionOptions& options);
}
