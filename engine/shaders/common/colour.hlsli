// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_COLOUR_HLSLI
#define VIBRANCE_COLOUR_HLSLI

float4 blend_over(float4 dst, float4 src) {
    float outA = src.a + dst.a * (1.0 - src.a);
    float3 outRgb = src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a);
    if (outA > 0.0001) {
        outRgb /= outA;
    }
    return float4(outRgb, outA);
}

#endif
