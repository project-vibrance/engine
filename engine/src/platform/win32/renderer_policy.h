// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/graphics/backend.h>
#include <optional>

namespace vibrance::win32
{
constexpr bool supports_shared_directx_composition(std::uint32_t build) noexcept
{
    return build >= 26100u;
}

constexpr RenderBackend select_render_backend(std::optional<RenderBackend> preference,
    std::optional<RenderBackend> overrideBackend) noexcept
{
    if (overrideBackend) return *overrideBackend;
    return preference.value_or(RenderBackend::eDirectX12);
}
}
