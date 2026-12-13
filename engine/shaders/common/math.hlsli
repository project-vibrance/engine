// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0


#ifndef VIBRANCE_SHADER_MATH_HLSLI
#define VIBRANCE_SHADER_MATH_HLSLI

float positive_modulo(float value, float period)
{
    return value - period * floor(value / period);
}

#endif
