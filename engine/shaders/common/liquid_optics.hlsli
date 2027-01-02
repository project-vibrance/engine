// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_LIQUID_OPTICS_HLSLI
#define VIBRANCE_LIQUID_OPTICS_HLSLI

#include "vibranceUI/graphics/liquid_glass.hlsli"

float3 liquid_tone(float3 colour, float clarity, float panel) {
    float luminance = dot(colour, float3(0.2126, 0.7152, 0.0722));
    float bounded = clamp(luminance, 0.0, 1.0);
    float mapped = lerp(glass_regular_tone(luminance, panel), 0.125 + luminance * 0.954, clarity);
    float chroma = lerp(lerp(1.29 - 0.39 * bounded, 1.27 - 0.50 * bounded, panel), 0.90, clarity);
    return max((float3)(mapped) + (colour - (float3)(luminance)) * chroma, (float3)(0.0));
}

float3 liquid_highlight(float3 colour, float amount, float clarity) {
    return colour + amount * lerp((float3)(0.24), 0.332 + colour * 0.573, clarity);
}

float liquid_surround(float distance, float rim, float clarity) {
    return (0.60 - 0.60 * clarity) * clamp(1.0 + distance * 0.5, 0.0, 1.0) * clamp(rim / 0.60, 0.0, 1.0);
}

#endif
