// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/bindings.hlsli"
#include "common/image.hlsli"

VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("r32ui") VIBRANCE_WRITE_ONLY RWTexture2D<uint> depthBuffer : register(u0, space0);
VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_WRITE_ONLY RWTexture2D<float4> colorBuffer : register(u1, space0);

struct ClearScreenConstants
{
    uint4 data;
};
VIBRANCE_PUSH_CONSTANT(ClearScreenConstants, pc);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {

    int2 screen_pos = (int2)(pc.data.yz) + (int2)(dispatchThread.xy);
    VIBRANCE_IMAGE_SIZE(colorBuffer, screen_size);

    if (screen_pos.x < 0 || screen_pos.x >= screen_size.x || screen_pos.y < 0 || screen_pos.y >= screen_size.y) {
        return;
    }

    if ((pc.data.x & 1u) != 0u) {
        uint depthClearValue = asuint(1.0);
        depthBuffer[screen_pos] = depthClearValue;
    }
    colorBuffer[screen_pos] = (float4)(0.0);
}
