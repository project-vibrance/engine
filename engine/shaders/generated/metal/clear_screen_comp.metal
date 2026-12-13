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

struct type_ConstantBuffer_ClearScreenConstants
{
    uint4 data;
};

static inline __attribute__((always_inline))
void src_main(thread const uint3& dispatchThread, texture2d<uint, access::write> depthBuffer, texture2d<float, access::write> colorBuffer, constant type_ConstantBuffer_ClearScreenConstants& pc)
{
    int2 screen_pos = int2(pc.data.yz) + int2(dispatchThread.xy);
    uint2 _62 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screen_sizeDimensions;
    screen_sizeDimensions.x = _62.x;
    screen_sizeDimensions.y = _62.y;
    int2 screen_size = int2(screen_sizeDimensions);
    bool temp_var_logical = true;
    if (!(screen_pos.x < 0))
    {
        temp_var_logical = screen_pos.x >= screen_size.x;
    }
    bool temp_var_logical_1 = true;
    if (!temp_var_logical)
    {
        temp_var_logical_1 = screen_pos.y < 0;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = screen_pos.y >= screen_size.y;
    }
    if (temp_var_logical_2)
    {
        return;
    }
    if ((pc.data.x & 1u) != 0u)
    {
        uint depthClearValue = 1065353216u;
        depthBuffer.write(uint4(depthClearValue), uint2(uint2(screen_pos)));
    }
    colorBuffer.write(float4(0.0), uint2(uint2(screen_pos)));
}

kernel void clear_screen_comp(constant type_ConstantBuffer_ClearScreenConstants& pc [[buffer(0)]], texture2d<float, access::write> colorBuffer [[texture(0)]], texture2d<uint, access::write> depthBuffer [[texture(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, depthBuffer, colorBuffer, pc);
}
