// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

struct Vertex
{
    float2 uv : TEXCOORD0;
    float4 position : SV_Position;
};

Vertex main(uint index : SV_VertexID)
{
    Vertex vertex;
    vertex.uv = float2((index << 1) & 2, index & 2);
    vertex.position = float4(vertex.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return vertex;
}
