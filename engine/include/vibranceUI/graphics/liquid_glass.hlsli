// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_LIQUID_GLASS_REFRACTION_H
#define VIBRANCE_LIQUID_GLASS_REFRACTION_H

#if defined(__cplusplus)
#include <algorithm>
#include <cmath>
namespace vibrance::glass {
#define GLASS_INLINE inline
#define GLASS_OUT(type) type&
#define GLASS_MIN std::min
#define GLASS_MAX std::max
#define GLASS_SQRT std::sqrt
#define GLASS_EXP std::exp
#else
#define GLASS_INLINE
#define GLASS_OUT(type) out type
#define GLASS_MIN min
#define GLASS_MAX max
#define GLASS_SQRT sqrt
#define GLASS_EXP exp
#endif

GLASS_INLINE float glass_clamp(float value, float low, float high)
{
    return GLASS_MIN(GLASS_MAX(value, low), high);
}

GLASS_INLINE float glass_ramp(float low, float high, float value)
{
    float fraction = glass_clamp((value - low) / (high - low), 0.0f, 1.0f);
    return fraction * fraction * (3.0f - 2.0f * fraction);
}

GLASS_INLINE float glass_panel_tone(float shortSide, float scale)
{
    return glass_ramp(60.0f, 108.0f, shortSide / scale);
}

GLASS_INLINE float glass_regular_tone(float luminance, float panel)
{
    float bounded = glass_clamp(luminance, 0.0f, 1.0f);
    float control = bounded * (0.99f - 0.39f * bounded);
    float large = bounded * (0.850f - bounded * (0.206f + 0.199f * bounded));
    return 0.125f + control + (large - control) * panel + GLASS_MAX(luminance - 1.0f, 0.0f) * 0.21f;
}

GLASS_INLINE float glass_clarity(float blurRadius)
{
    return 1.0f - glass_clamp(blurRadius / 11.6f, 0.0f, 1.0f);
}

GLASS_INLINE float glass_edge_thickness(float width, float height, float clarity, float scale)
{
    return GLASS_MAX(GLASS_MIN(GLASS_MIN(width, height) * (0.25f + 0.11f * clarity), 20.0f * scale), 1.0f);
}

GLASS_INLINE float glass_refraction_strength(float width, float height, float amount, float clarity, float scale)
{
    float depth = GLASS_MIN(GLASS_MIN(width, height) * (0.50f + 0.15f * clarity), 60.0f * scale);
    return depth * glass_clamp(amount, 0.0f, 1.0f) / 0.70f;
}

GLASS_INLINE float glass_dispersion_strength(float amount)
{
    return glass_clamp(amount, 0.0f, 1.0f) * 0.65f;
}

GLASS_INLINE float glass_rim_diffusion(float blurRadius, float band)
{
    float spread = glass_clamp((blurRadius - 0.5f) / 17.5f, 0.0f, 1.0f);
    float frost = spread * spread * (3.0f - 2.0f * spread) * (1.0f - 0.82f * band * band);
    return frost * frost * frost;
}

GLASS_INLINE float glass_panel_diffusion(float blurRadius, float band, float shortSide, float scale)
{
    float diffusion = glass_rim_diffusion(blurRadius, band);
    float frost = 0.83f * glass_ramp(60.0f, 165.0f, shortSide / scale) * (1.0f - glass_clarity(blurRadius));
    return diffusion + (1.0f - diffusion) * frost;
}

GLASS_INLINE float glass_rim_width(float shortSide)
{
    return glass_clamp(0.76f + shortSide * 0.012f, 0.90f, 1.90f);
}

GLASS_INLINE void glass_rim_response(float distance, float width, float normalX,
    float normalY, float strength, float light, bool painted,
    GLASS_OUT(float) highlight, GLASS_OUT(float) shade)
{
    float depth = -distance / width;
    float side = normalX * normalX;
    if (painted)
    {
        float facing = -normalY - 0.12f * normalX;
        float key = glass_clamp(facing, 0.0f, 1.0f);
        float counter = glass_clamp(-facing, 0.0f, 1.0f);
        float focus = key * key + 0.88f * counter * counter;
        float direction = focus * (0.72f + 0.28f * focus * focus);
        float coreDistance = depth - 0.95f;
        float core = GLASS_EXP(-coreDistance * coreDistance / 0.69f);
        float shoulder = depth - 1.65f;
        float soft = GLASS_EXP(-shoulder * shoulder / 2.65f);
        float edgeDistance = depth - 0.20f;
        float contour = GLASS_EXP(-edgeDistance * edgeDistance / 0.51f);
        highlight = strength * light * (0.55f * direction * core + (0.026f + 0.091f * direction) * soft);
        shade = strength * ((0.27f + 0.13f * side) * contour + 0.065f * side * soft);
        return;
    }
    float inside = GLASS_MAX(depth, 0.0f);
    float upright = normalY * normalY;
    float falloff = glass_clamp((inside - 0.2f) / 1.1f, 0.0f, 1.0f);
    float fade = glass_clamp(1.0f - inside / 7.5f, 0.0f, 1.0f);
    float core = 0.79f * upright * GLASS_SQRT(upright) * (1.0f - falloff * falloff * (3.0f - 2.0f * falloff));
    float tail = 0.223f * upright * upright * upright * upright * fade * fade;
    highlight = strength * light * (core + tail) / 0.60f;
    shade = strength * 0.65f * side * side * GLASS_EXP(-inside * inside / 0.36f);
}

GLASS_INLINE float glass_lens_band(float distance, float edge, float width, float height, float normalX)
{
    return glass_clamp(1.0f + distance / GLASS_MAX(edge, 1.0f), 0.0f, 1.0f);
}

GLASS_INLINE void glass_corner_normal(float localX, float localY, float width, float height, float radius,
    float contourX, float contourY, GLASS_OUT(float) normalX, GLASS_OUT(float) normalY)
{
    float turn = GLASS_MIN(radius * 1.528665f, GLASS_MIN(width, height) * 0.5f);
    float x = localX - glass_clamp(localX, turn, width - turn);
    float y = localY - glass_clamp(localY, turn, height - turn);
    float reach = GLASS_SQRT(x * x + y * y);
    normalX = reach > 0.0001f ? x / reach : contourX;
    normalY = reach > 0.0001f ? y / reach : contourY;
}

GLASS_INLINE void glass_lens_offset(float distance, float edge, float strength,
    float normalX, float normalY, float localX, float localY, float width, float height,
    GLASS_OUT(float) offsetX, GLASS_OUT(float) offsetY)
{
    float band = glass_lens_band(distance, edge, width, height, normalX);
    float travel = strength * (1.0f - GLASS_SQRT(GLASS_MAX(1.0f - band * band, 0.0f)));
    offsetX = -normalX * travel;
    offsetY = -normalY * travel;
}

GLASS_INLINE float glass_lens_footprint(float distance, float edge, float strength,
    float normalX, float normalY, float localX, float localY, float width, float height)
{
    float forwardX, forwardY, backwardX, backwardY;
    glass_lens_offset(distance + 0.5f, edge, strength, normalX, normalY,
        localX + normalX * 0.5f, localY + normalY * 0.5f, width, height, forwardX, forwardY);
    glass_lens_offset(distance - 0.5f, edge, strength, normalX, normalY,
        localX - normalX * 0.5f, localY - normalY * 0.5f, width, height, backwardX, backwardY);
    float dx = normalX + forwardX - backwardX;
    float dy = normalY + forwardY - backwardY;
    return glass_clamp(GLASS_SQRT(dx * dx + dy * dy), 1.0f, 8.0f);
}

GLASS_INLINE float glass_magnifier_offset(float distance, float shortSide, float channel)
{
    float depth = glass_clamp(-distance / GLASS_MAX(shortSide, 1.0f), 0.0f, 0.5f);
    float split = channel * (1.0f - glass_ramp(0.10f, 0.19f, depth));
    depth = GLASS_MAX(depth + 0.009f * split, 0.0f);
    float inner = 1.0f - glass_clamp(depth / 0.095f, 0.0f, 1.0f);
    float shoulder = 1.0f - inner * inner * GLASS_SQRT(inner);
    return shortSide * 0.1987f * GLASS_EXP(-3.48f * depth) * shoulder * (1.0f - 0.04f * split);
}

GLASS_INLINE float glass_magnifier_spread(float distance, float shortSide)
{
    float depth = glass_clamp(-distance / GLASS_MAX(shortSide, 1.0f), 0.0f, 0.5f);
    return shortSide * 0.056f * GLASS_MAX(1.0f - depth / 0.20f, 0.0f);
}

GLASS_INLINE float glass_thumb_shade(float distance, float width, float normalX, float strength)
{
    float offset = (-distance / width - 0.25f) / 0.52f;
    return strength / 0.60f * 0.36f * GLASS_SQRT(normalX * normalX) * GLASS_EXP(-offset * offset);
}

GLASS_INLINE float glass_knob_offset(float distance, float shortSide)
{
    float band = glass_clamp(1.0f + distance / GLASS_MAX(shortSide * 0.177f, 1.0f), 0.0f, 1.0f);
    return -shortSide * 0.33f * (1.0f - GLASS_SQRT(GLASS_MAX(1.0f - band * band, 0.0f)));
}

#if defined(__cplusplus)
}
#endif
#undef GLASS_INLINE
#undef GLASS_OUT
#undef GLASS_MIN
#undef GLASS_MAX
#undef GLASS_SQRT
#undef GLASS_EXP
#endif
