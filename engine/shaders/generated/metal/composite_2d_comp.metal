// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#if __METAL_VERSION__ >= 230
#include <metal_raytracing>
using namespace metal::raytracing;
#endif

using namespace metal;

struct type_ConstantBuffer_Composite2DConstants
{
    uint4 data;
    float4 fadeRect;
    float4 fadeParameters;
};

static inline __attribute__((always_inline))
float4 blend_over(thread const float4& dst, thread const float4& src)
{
    float outA = src.w + (dst.w * (1.0 - src.w));
    float3 outRgb = (src.xyz * src.w) + ((dst.xyz * dst.w) * (1.0 - src.w));
    if (outA > 9.9999997473787516355514526367188e-05)
    {
        outRgb /= float3(outA);
    }
    return float4(outRgb, outA);
}

static inline __attribute__((always_inline))
void src_main(thread const uint3& dispatchThread, texture2d<float> sceneColorBuffer, texture2d<float, access::write> tempSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, texture2d<float, access::write> compositionSurface, constant type_ConstantBuffer_Composite2DConstants& pc)
{
    int2 pixel = int2(dispatchThread.xy + pc.data.yz);
    uint2 _96 = uint2(sceneColorBuffer.get_width(), sceneColorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _96.x;
    screenSizeDimensions.y = _96.y;
    int2 screenSize = int2(screenSizeDimensions);
    bool temp_var_logical = true;
    if (!(pixel.x < 0))
    {
        temp_var_logical = pixel.y < 0;
    }
    bool temp_var_logical_1 = true;
    if (!temp_var_logical)
    {
        temp_var_logical_1 = pixel.x >= screenSize.x;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = pixel.y >= screenSize.y;
    }
    if (temp_var_logical_2)
    {
        return;
    }
    float4 sceneColor = sceneColorBuffer.read(uint2(uint2(pixel)));
    float4 staticColor = float4(0.0);
    if ((pc.data.x & 8u) == 0u)
    {
        staticColor = uiStaticSurface.read(uint2(uint2(pixel)));
    }
    float4 color = float4(0.0);
    if ((pc.data.x & 1u) != 0u)
    {
        color = uiExternalBackdropSurface.read(uint2(uint2(pixel)));
    }
    if ((pc.data.x & 8u) != 0u)
    {
        float4 param_var_dst = color;
        float4 param_var_src = sceneColor;
        color = blend_over(param_var_dst, param_var_src);
    }
    else
    {
        float4 param_var_dst_1 = color;
        float4 param_var_src_1 = staticColor;
        color = blend_over(param_var_dst_1, param_var_src_1);
        float4 param_var_dst_2 = color;
        float4 param_var_src_2 = sceneColor;
        color = blend_over(param_var_dst_2, param_var_src_2);
    }
    if ((pc.data.x & 16u) != 0u)
    {
        float2 samplePoint = float2(pixel) + float2(0.5);
        float alpha = 1.0;
        bool temp_var_logical_3 = true;
        if (!(samplePoint.x < pc.fadeRect.x))
        {
            temp_var_logical_3 = samplePoint.x >= (pc.fadeRect.x + pc.fadeRect.z);
        }
        bool temp_var_logical_4 = true;
        if (!temp_var_logical_3)
        {
            temp_var_logical_4 = samplePoint.y < pc.fadeRect.y;
        }
        bool temp_var_logical_5 = true;
        if (!temp_var_logical_4)
        {
            temp_var_logical_5 = samplePoint.y >= (pc.fadeRect.y + pc.fadeRect.w);
        }
        if (temp_var_logical_5)
        {
            alpha = 0.0;
        }
        else
        {
            if (pc.fadeParameters.x > 0.0)
            {
                alpha = precise::min(alpha, smoothstep(0.0, pc.fadeParameters.x, samplePoint.y - pc.fadeRect.y));
            }
            if (pc.fadeParameters.y > 0.0)
            {
                alpha = precise::min(alpha, smoothstep(0.0, pc.fadeParameters.y, (pc.fadeRect.y + pc.fadeRect.w) - samplePoint.y));
            }
            alpha = mix(pc.fadeParameters.z, 1.0, alpha);
        }
        color.w *= alpha;
    }
    if ((pc.data.x & 4u) != 0u)
    {
        bool premultiply = (pc.data.x & 32u) != 0u;
        float3 temp_var_ternary;
        if (premultiply)
        {
            temp_var_ternary = color.xyz * color.w;
        }
        else
        {
            temp_var_ternary = color.xyz;
        }
        tempSurface.write(float4(temp_var_ternary, color.w), uint2(uint2(pixel)));
    }
    if ((pc.data.x & 2u) != 0u)
    {
        compositionSurface.write(float4(color.xyz * color.w, color.w), uint2(uint2(pixel)));
    }
}

kernel void composite_2d_comp(constant type_ConstantBuffer_Composite2DConstants& pc [[buffer(0)]], texture2d<float> sceneColorBuffer [[texture(0)]], texture2d<float> uiStaticSurface [[texture(1)]], texture2d<float> uiExternalBackdropSurface [[texture(2)]], texture2d<float, access::write> tempSurface [[texture(3)]], texture2d<float, access::write> compositionSurface [[texture(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, compositionSurface, pc);
}
