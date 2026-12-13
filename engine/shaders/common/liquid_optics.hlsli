// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_LIQUID_OPTICS_HLSLI
#define VIBRANCE_LIQUID_OPTICS_HLSLI

#include "vibranceUI/graphics/liquid_glass.hlsli"

float3 liquid_tone(float3 colour) {
    float luminance = dot(colour, float3(0.2126, 0.7152, 0.0722));
    float bounded = clamp(luminance, 0.0, 1.0);
    float mapped = 0.125 + bounded * (0.99 - 0.39 * bounded) + max(luminance - 1.0, 0.0) * 0.21;
    if (mapped < luminance) return colour * (mapped / max(luminance, 0.0001));
    return colour + max((float3)(1.0) - colour, (float3)(0.0)) *
        ((mapped - luminance) / max(1.0 - luminance, 0.0001));
}

#endif
