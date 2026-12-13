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

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct type_ConstantBuffer_Hosted3DCompositeConstants
{
    uint4 dispatchRect;
};

static inline __attribute__((always_inline))
int2 scale_pixel_to_image(thread const int2& pixel, thread const int2& dstSize, thread const int2& srcSize)
{
    float2 uv = (float2(pixel) + float2(0.5)) / precise::max(float2(dstSize), float2(1.0));
    return clamp(int2(uv * float2(srcSize)), int2(0), srcSize - int2(1));
}

static inline __attribute__((always_inline))
float4 blend_premultiplied_over(thread const float4& dst, thread const float4& src)
{
    float srcA = fast::clamp(src.w, 0.0, 1.0);
    float outA = srcA + (dst.w * (1.0 - srcA));
    float3 outRgbPremultiplied = src.xyz + ((dst.xyz * dst.w) * (1.0 - srcA));
    float3 temp_var_ternary;
    if (outA > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = outRgbPremultiplied / float3(outA);
    }
    else
    {
        temp_var_ternary = float3(0.0);
    }
    float3 outRgb = temp_var_ternary;
    return float4(outRgb, outA);
}

static inline __attribute__((always_inline))
void src_main(thread const uint3& dispatchThread, texture2d<float, access::read_write> colorBuffer, texture2d<float> modelColorBuffer, constant type_ConstantBuffer_Hosted3DCompositeConstants& pc)
{
    bool temp_var_logical = true;
    if (!(dispatchThread.x >= pc.dispatchRect.z))
    {
        temp_var_logical = dispatchThread.y >= pc.dispatchRect.w;
    }
    if (temp_var_logical)
    {
        return;
    }
    int2 pixel = int2(pc.dispatchRect.xy) + int2(dispatchThread.xy);
    uint2 _99 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _99.x;
    screenSizeDimensions.y = _99.y;
    int2 screenSize = int2(screenSizeDimensions);
    bool temp_var_logical_1 = true;
    if (!(pixel.x < 0))
    {
        temp_var_logical_1 = pixel.y < 0;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = pixel.x >= screenSize.x;
    }
    bool temp_var_logical_3 = true;
    if (!temp_var_logical_2)
    {
        temp_var_logical_3 = pixel.y >= screenSize.y;
    }
    if (temp_var_logical_3)
    {
        return;
    }
    uint2 _138 = uint2(modelColorBuffer.get_width(), modelColorBuffer.get_height());
    uint2 modelSizeDimensions;
    modelSizeDimensions.x = _138.x;
    modelSizeDimensions.y = _138.y;
    int2 modelSize = int2(modelSizeDimensions);
    int2 param_var_pixel = pixel;
    int2 param_var_dstSize = screenSize;
    int2 param_var_srcSize = modelSize;
    float4 modelColor = modelColorBuffer.read(uint2(uint2(scale_pixel_to_image(param_var_pixel, param_var_dstSize, param_var_srcSize))));
    if (modelColor.w <= 0.001000000047497451305389404296875)
    {
        return;
    }
    spvImageFence(colorBuffer);
    float4 sceneColor = colorBuffer.read(uint2(uint2(pixel)));
    float4 param_var_dst = sceneColor;
    float4 param_var_src = modelColor;
    colorBuffer.write(blend_premultiplied_over(param_var_dst, param_var_src), uint2(uint2(pixel)));
}

kernel void hosted_3d_composite_comp(constant type_ConstantBuffer_Hosted3DCompositeConstants& pc [[buffer(0)]], texture2d<float, access::read_write> colorBuffer [[texture(0)]], texture2d<float> modelColorBuffer [[texture(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, colorBuffer, modelColorBuffer, pc);
}
