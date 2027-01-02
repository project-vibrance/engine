// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cmath>
#include "liquid_glass_refraction.h"

namespace vibrance::glass
{
inline float blur_radius(float amount)
{
    return std::sqrt(std::clamp(amount, 0.0f, 1.0f)) * 30.0f;
}

inline float edge_thickness(float width, float height, float blur = 0.0f, float scale = 1.0f)
{
    return glass_edge_thickness(width, height, glass_clarity(blur), scale);
}

struct NativeLens
{
    float edge = 0.0f;
    float depth = 0.0f;
};

inline NativeLens native_lens(float width, float height, float amount, float blur, float scale)
{
    scale = std::max(scale, 0.5f);
    return { edge_thickness(width, height, blur, scale),
        glass_refraction_strength(width, height, amount, glass_clarity(blur), scale) };
}

inline NativeLens legacy_native_lens(float width, float height, float amount, float blur, float scale)
{
    scale = std::max(scale, 0.5f);
    const NativeLens lens = native_lens(width, height, amount, blur, scale);
    const float panel = glass_ramp(56.0f, 160.0f, std::min(width, height) / scale);
    return { std::max(lens.edge * (0.71f - 0.31f * panel), 3.0f), lens.depth * (0.94f - 0.24f * panel) };
}

inline bool deeper_lens(const NativeLens& candidate, const NativeLens& current)
{
    return candidate.depth + candidate.edge > current.depth + current.edge;
}

template<typename Contour>
inline NativeLens contour_native_lens(const Contour& contour, float amount, float blur, float scale, bool arcLens = true)
{
    return arcLens ? native_lens(contour.width, contour.height, amount, blur, scale) :
        legacy_native_lens(contour.width, contour.height, amount, blur, scale);
}

inline float sampling_radius(float diffusionRadius, float width, float height)
{
    return std::max(diffusionRadius, std::min(std::min(width, height) * 0.5f, 28.5f));
}
}
