// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/bindings.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"

struct Vertex
{
    float3 position;
    float3 color;
};

VIBRANCE_IMAGE_FORMAT("r32ui") RWTexture2D<uint> depthBuffer : register(u0, space0);
VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);
ByteAddressBuffer mesh : register(t0, space1);
struct RasterConstants
{
    float4x4 worldToClip;
    uint firstTriangle;
    uint drawTriangleCount;
    uint rasterPass;
    uint flags;
    float4 viewportRect;
    float4 clipRect;
    float4 materialColor;
};
VIBRANCE_PUSH_CONSTANT(RasterConstants, raster);

Vertex load_vertex(uint index)
{
    uint base = 16u + index * 128u;
    Vertex vertex;
    vertex.position = asfloat(mesh.Load3(base));
    vertex.color = asfloat(mesh.Load3(base + 16u));
    return vertex;
}

float3 get_barycentric_coordinate(float2 a, float2 b, float2 c, float2 p) {

    float3 bc = cross(float3(a.x - p.x, b.x - a.x, c.x - a.x), float3(a.y - p.y, b.y - a.y, c.y - a.y));

    if (abs(bc.x) < 0.000001) {
        return float3(-1, 1, 1);
    }

    return float3(1 - (bc.y + bc.z) / bc.x, bc.y / bc.x, bc.z / bc.x);
}

float4 resolved_viewport() {
    VIBRANCE_IMAGE_SIZE(colorBuffer, imageSize);
    if (raster.viewportRect.z <= 0.0 || raster.viewportRect.w <= 0.0) {
        return float4(0.0, 0.0, imageSize.x, imageSize.y);
    }
    return raster.viewportRect;
}

float4 resolved_clip_rect(float4 viewport) {
    if (raster.clipRect.z <= 0.0 || raster.clipRect.w <= 0.0) {
        return viewport;
    }
    return raster.clipRect;
}

void write_fragment(int2 pixel, float depth, float3 vertexColor) {
    uint depth_value = asuint(depth);
    if (raster.rasterPass == 0u) {
        InterlockedMin(depthBuffer[pixel], depth_value);
    } else if (depthBuffer[pixel] == depth_value) {
        float4 src = float4(clamp(vertexColor, (float3)(0.0), (float3)(1.0)) * raster.materialColor.rgb,
            clamp(raster.materialColor.a, 0.0, 1.0));
        if (src.a <= 0.001) {
            return;
        }
        colorBuffer[pixel] = blend_over(colorBuffer[pixel], src);
    }
}

bool project_vertex(Vertex vertex, float4 viewport, out float2 screen_pos, out float depth) {
    float4 clip_pos = mul(raster.worldToClip, float4(vertex.position, 1.0));
    if (clip_pos.w <= 0.0) {
        screen_pos = 0.0;
        depth = 0.0;
        return false;
    }

    float3 ndc = clip_pos.xyz / clip_pos.w;
    screen_pos = viewport.xy + viewport.zw * 0.5 * (1.0 + ndc.xy);
    float localDepth = clamp(ndc.z, 0.0, 1.0);
    float depthLayer = float(raster.flags & 65535u);
    depth = clamp((depthLayer + localDepth) / 65535.0, 0.0, 1.0);
    return true;
}

[numthreads(64, 1, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {

    int index = int(dispatchThread.x);
    VIBRANCE_IMAGE_SIZE(colorBuffer, imageSize);
    float4 viewport = resolved_viewport();
    float4 clipRect = resolved_clip_rect(viewport);

    if (index >= int(raster.drawTriangleCount)) {
        return;
    }

    uint triangle_id = raster.firstTriangle + uint(index);
    if (triangle_id >= mesh.Load(0)) {
        return;
    }
    int triangle_index = 3 * int(triangle_id);

    Vertex vertex_a = load_vertex(triangle_index);
    Vertex vertex_b = load_vertex(triangle_index + 1);
    Vertex vertex_c = load_vertex(triangle_index + 2);

    float3 color_a = vertex_a.color;
    float3 color_b = vertex_b.color;
    float3 color_c = vertex_c.color;
    float2 pos_a;
    float2 pos_b;
    float2 pos_c;
    float depth_a;
    float depth_b;
    float depth_c;

    if (!project_vertex(vertex_a, viewport, pos_a, depth_a) ||
        !project_vertex(vertex_b, viewport, pos_b, depth_b) ||
        !project_vertex(vertex_c, viewport, pos_c, depth_c)) {
        return;
    }

    int2 bbox_min = (int2)(floor(min(pos_a, min(pos_b, pos_c))));
    int2 bbox_max = (int2)(ceil(max(pos_a, max(pos_b, pos_c))));
    int2 clip_min = max((int2)(floor(clipRect.xy)), (int2)(0));
    int2 clip_max = min((int2)(ceil(clipRect.xy + clipRect.zw)) - (int2)(1), imageSize - (int2)(1));

    if (clip_max.x < clip_min.x || clip_max.y < clip_min.y) {
        return;
    }

    bool covered = false;
    for (int x = max(clip_min.x, bbox_min.x); x <= min(clip_max.x, bbox_max.x); x++) {
        for (int y = max(clip_min.y, bbox_min.y); y <= min(clip_max.y, bbox_max.y); y++) {

            float3 bc = get_barycentric_coordinate(pos_a, pos_b, pos_c, float2(float(x) + 0.5, float(y) + 0.5));
            if (bc.x < 0 || bc.y < 0 || bc.z < 0) {
                continue;
            }

            int2 pixel = int2(x, y);
            float depth = bc.x * depth_a + bc.y * depth_b + bc.z * depth_c;
            float3 vertexColor = bc.x * color_a + bc.y * color_b + bc.z * color_c;
            write_fragment(pixel, depth, vertexColor);
            covered = true;
        }
    }

    if (!covered) {
        float2 triangleCenter = (pos_a + pos_b + pos_c) / 3.0;
        int2 pixel = (int2)(floor(triangleCenter));
        if (pixel.x >= clip_min.x && pixel.x <= clip_max.x && pixel.y >= clip_min.y && pixel.y <= clip_max.y) {
            write_fragment(pixel, (depth_a + depth_b + depth_c) / 3.0, (color_a + color_b + color_c) / 3.0);
        }
    }
}
