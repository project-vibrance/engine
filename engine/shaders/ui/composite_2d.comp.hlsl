// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/bindings.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> sceneColorBuffer : register(u1, space0);
VIBRANCE_METAL_TEXTURE(3) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_WRITE_ONLY RWTexture2D<float4> tempSurface : register(u0, space1);
VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiBlurSurface : register(u2, space1);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiStaticSurface : register(u4, space1);
VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiStaticBlurSurface : register(u5, space1);
VIBRANCE_METAL_TEXTURE(2) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiExternalBackdropSurface : register(u6, space1);
VIBRANCE_METAL_TEXTURE(4) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_WRITE_ONLY RWTexture2D<float4> compositionSurface : register(u7, space1);

static const uint COMPOSITE_USE_EXTERNAL_BACKDROP_UNDERLAY = 1u << 0;
static const uint COMPOSITE_WRITE_COMPOSITION_SURFACE = 1u << 1;
static const uint COMPOSITE_WRITE_NATIVE_SURFACE = 1u << 2;
static const uint COMPOSITE_PREMULTIPLY_NATIVE_SURFACE = 1u << 5;

struct Composite2DConstants
{
    uint4 data;
    float4 fadeRect;
    float4 fadeParameters;
};
VIBRANCE_PUSH_CONSTANT(Composite2DConstants, pc);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {
    int2 pixel = (int2)(dispatchThread.xy + pc.data.yz);
    VIBRANCE_IMAGE_SIZE(sceneColorBuffer, screenSize);
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= screenSize.x || pixel.y >= screenSize.y) {
        return;
    }

    float4 sceneColor = sceneColorBuffer[pixel];
#if defined(VIBRANCE_METAL)
    float4 staticColor = (float4)(0.0);
    if ((pc.data.x & 8u) == 0u) {
        staticColor = uiStaticSurface[pixel];
    }
#else
    float4 staticColor = uiStaticSurface[pixel];
#endif

    float4 color = (float4)(0.0);
    if ((pc.data.x & COMPOSITE_USE_EXTERNAL_BACKDROP_UNDERLAY) != 0u) {
        color = uiExternalBackdropSurface[pixel];
    }
#if defined(VIBRANCE_METAL)

    if ((pc.data.x & 8u) != 0u) {
        color = blend_over(color, sceneColor);
    } else
#endif
    {
        color = blend_over(color, staticColor);
        color = blend_over(color, sceneColor);
    }
    if ((pc.data.x & 16u) != 0u) {
        float2 samplePoint = (float2)(pixel) + (float2)(0.5);
        float alpha = 1.0;
        if (samplePoint.x < pc.fadeRect.x || samplePoint.x >= pc.fadeRect.x + pc.fadeRect.z ||
            samplePoint.y < pc.fadeRect.y || samplePoint.y >= pc.fadeRect.y + pc.fadeRect.w) {
            alpha = 0.0;
        } else {
            if (pc.fadeParameters.x > 0.0)
                alpha = min(alpha, smoothstep(0.0, pc.fadeParameters.x, samplePoint.y - pc.fadeRect.y));
            if (pc.fadeParameters.y > 0.0)
                alpha = min(alpha, smoothstep(0.0, pc.fadeParameters.y, pc.fadeRect.y + pc.fadeRect.w - samplePoint.y));
            alpha = lerp(pc.fadeParameters.z, 1.0, alpha);
        }
        color.a *= alpha;
    }
    if ((pc.data.x & COMPOSITE_WRITE_NATIVE_SURFACE) != 0u) {
        bool premultiply = (pc.data.x & COMPOSITE_PREMULTIPLY_NATIVE_SURFACE) != 0u;
        tempSurface[pixel] = float4(premultiply ? color.rgb * color.a : color.rgb, color.a);
    }
    if ((pc.data.x & COMPOSITE_WRITE_COMPOSITION_SURFACE) != 0u) {
        compositionSurface[pixel] = float4(color.rgb * color.a, color.a);
    }
}
