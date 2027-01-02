// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "composition_bridge_abi.h"
#include "liquid_glass_cap_policy.h"
#include "liquid_glass_dwm_protocol.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace vibrance::win32
{
inline std::uint32_t composition_supported_material_flags(
    std::uint32_t requested, std::uint32_t capabilities) noexcept
{


    requested &= ~4u;
    return capabilities & liquidDwmPreserveBackdropColour ? requested : requested & ~2u;
}

inline float composition_hide_glass_under_content(const VibranceCompositionRegion& region,
    float cropTop, float inset, float (&viewportRect)[4], float (&viewportFade)[4]) noexcept
{
    if ((region.paintCapGradient & 4u) == 0u || region.capGradient[0] < 1.0f) return 1.0f;
    const bool solid = region.capGradient[1] >= 1.0f;
    const float visibility = solid ? 0.0f : 1.0f - std::max(region.capGradient[1], 0.0f);
    if (!solid && viewportFade[3] != 0.0f) return visibility;
    constexpr float outside = 65536.0f;
    const float height = region.height - cropTop;
    const float start = solid ? outside :
        std::clamp(region.capGradient[2] * region.height - cropTop, 0.0f, height);
    viewportRect[0] = -inset;
    viewportRect[1] = start;
    viewportRect[2] = region.width + inset * 2.0f;
    viewportRect[3] = solid ? 1.0f : std::max(height - start, 1.0f);
    viewportFade[0] = solid ? 0.0f : std::min((region.capGradient[3] - region.capGradient[2]) *
        region.height * 0.16f / visibility, 65536.0f);
    viewportFade[1] = viewportFade[2] = 0.0f;
    viewportFade[3] = 1.0f;
    return visibility;
}

inline bool composition_liquid_rim_clock_required(
    const VibranceCompositionRegion& region) noexcept
{
    return region.liquidRim > 0.0f && (region.flags & 2u) == 0u &&
        region.opacity > 0.001f && !liquid_glass_cap_fully_opaque(
            (region.paintCapGradient & 5u) != 0u,
            region.capGradient[0], region.capGradient[1]);
}

inline std::array<float, 4> composition_fallback_tint(
    const VibranceCompositionRegion& region) noexcept
{


    if (region.material == 2u)
        return { region.liquidTintRed, region.liquidTintGreen,
            region.liquidTintBlue, region.liquidTintAlpha };
    return { region.tintRed, region.tintGreen, region.tintBlue, region.tintAlpha };
}

enum class CompositionLensSource { eNone, eScene, eHost };

inline CompositionLensSource composition_fallback_lens_source(const VibranceCompositionRegion& region,
    std::uint32_t windowsBuild, bool hostBackdropAvailable) noexcept
{
    if (region.material != 2u) return CompositionLensSource::eNone;
    if (windowsBuild >= 22621u && hostBackdropAvailable)
        return region.liquidRefraction > 0.0f ? CompositionLensSource::eHost : CompositionLensSource::eNone;
    return region.liquidBackend != 2u && region.viewportFade[3] == 0.0f ?
        CompositionLensSource::eScene : CompositionLensSource::eNone;
}

inline bool same_composition_region_effect_graph(VibranceCompositionRegion left,
    VibranceCompositionRegion right, bool shaderOnly, std::uint32_t windowsBuild, bool hostBackdropAvailable) noexcept
{


    if (shaderOnly) return true;
    const auto lensSource = composition_fallback_lens_source(left, windowsBuild, hostBackdropAvailable);
    if (lensSource != composition_fallback_lens_source(right, windowsBuild, hostBackdropAvailable)) return false;


    const auto clearGeometry = [](VibranceCompositionRegion& region) {
        region.shape = 0u;
        region.x = region.y = region.width = region.height = 0.0f;
        region.cornerRadius = region.topLeftRadius = region.topRightRadius = 0.0f;
        region.bottomRightRadius = region.bottomLeftRadius = 0.0f;
        region.squircleAmount = region.squirclePower = 0.0f;
        region.notchAmount = region.notchDepth = region.opacity = 0.0f;
        region.contourCount = 0u;
        region.hasExclusion = 0u;
        std::fill_n(region.viewportRect, 4u, 0.0f);
        std::fill_n(region.viewportFade, 3u, 0.0f);
        region.paintCapGradient = 0u;
        region.flags &= 1u;
        std::fill_n(region.capGradient, 4u, 0.0f);
        std::fill_n(region.contours, 3u, VibranceCompositionContour {});
        region.exclusion = {};
    };
    clearGeometry(left);
    clearGeometry(right);
    if (lensSource == CompositionLensSource::eHost)
        left.liquidRefraction = right.liquidRefraction = 0.0f;
    if (left.material == 2u && right.material == 2u &&
        left.liquidBackend == 2u && right.liquidBackend == 2u)
    {


        left.liquidRefraction = right.liquidRefraction = 0.0f;
        left.liquidRim = right.liquidRim = 0.0f;
        left.liquidDispersion = right.liquidDispersion = 0.0f;
    }
    return std::memcmp(&left, &right, sizeof(left)) == 0;
}
}
