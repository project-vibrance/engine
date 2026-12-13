// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/bindings.hlsli"
#include "common/image.hlsli"

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> modelColorBuffer : register(u1, space1);

struct Hosted3DCompositeConstants
{
    uint4 dispatchRect;
};
VIBRANCE_PUSH_CONSTANT(Hosted3DCompositeConstants, pc);

float4 blend_premultiplied_over(float4 dst, float4 src) {
    float srcA = clamp(src.a, 0.0, 1.0);
    float outA = srcA + dst.a * (1.0 - srcA);
    float3 outRgbPremultiplied = src.rgb + dst.rgb * dst.a * (1.0 - srcA);
    float3 outRgb = outA > 0.0001 ? outRgbPremultiplied / outA : (float3)(0.0);
    return float4(outRgb, outA);
}

int2 scale_pixel_to_image(int2 pixel, int2 dstSize, int2 srcSize) {
    float2 uv = ((float2)(pixel) + (float2)(0.5)) / max((float2)(dstSize), (float2)(1.0));
    return clamp((int2)(uv * (float2)(srcSize)), (int2)(0), srcSize - (int2)(1));
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {
    if (dispatchThread.x >= pc.dispatchRect.z ||
        dispatchThread.y >= pc.dispatchRect.w) {
        return;
    }

    int2 pixel = (int2)(pc.dispatchRect.xy) + (int2)(dispatchThread.xy);
    VIBRANCE_IMAGE_SIZE(colorBuffer, screenSize);
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= screenSize.x || pixel.y >= screenSize.y) {
        return;
    }

    VIBRANCE_IMAGE_SIZE(modelColorBuffer, modelSize);
    float4 modelColor = modelColorBuffer[scale_pixel_to_image(pixel, screenSize, modelSize)];
    if (modelColor.a <= 0.001) {
        return;
    }

    float4 sceneColor = colorBuffer[pixel];
    colorBuffer[pixel] = blend_premultiplied_over(sceneColor, modelColor);
}
