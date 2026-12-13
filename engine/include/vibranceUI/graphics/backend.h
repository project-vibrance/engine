// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/export.h>
#include <cstdint>
#include <string_view>




enum class RenderBackend : std::uint32_t
{
    eVulkan = 0u,
    eDirectX11 = 1u,
    eDirectX12 = 2u,
    eMetal = 3u
};

enum class PresentationBackend : std::uint32_t
{
    eNative = 0u,
    eWindowsCompositionD3D11 = 1u,
    eWindowsCompositionD3D12 = 2u
};


constexpr RenderBackend default_render_backend() noexcept
{
#if defined(__APPLE__)
    return RenderBackend::eMetal;
#elif defined(_WIN32)
    return RenderBackend::eDirectX12;
#else
    return RenderBackend::eVulkan;
#endif
}

constexpr std::string_view render_backend_name(RenderBackend backend) noexcept
{
    switch (backend)
    {
    case RenderBackend::eVulkan: return "Vulkan";
    case RenderBackend::eDirectX11: return "DirectX 11";
    case RenderBackend::eDirectX12: return "DirectX 12";
    case RenderBackend::eMetal: return "Metal";
    }
    return "Unknown";
}

#if defined(_WIN32)
VIBRANCE_ENGINE_API RenderBackend configured_render_backend() noexcept;
VIBRANCE_ENGINE_API void set_render_backend_preference(RenderBackend backend) noexcept;
#else
constexpr RenderBackend configured_render_backend() noexcept { return default_render_backend(); }
#endif
