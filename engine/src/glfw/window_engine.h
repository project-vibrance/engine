// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/renderer.h>

namespace vibrance::glfw
{
std::unique_ptr<Engine> create_window_engine(const EngineCreateInfo& info);
}
