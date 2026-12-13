// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_MESH_INTERFACE_HLSLI
#define VIBRANCE_MESH_INTERFACE_HLSLI

#include "bindings.hlsli"

struct PushConstants
{
    float4x4 worldToClip;
    float4 normalToWorld0;
    float4 normalToWorld1;
    float4 normalToWorld2;
    float4 materialColor;
};
VIBRANCE_PUSH_CONSTANT(PushConstants, pc);

struct MeshVaryings
{
    VIBRANCE_LOCATION(0) float3 baseColor : TEXCOORD0;
    VIBRANCE_LOCATION(1) float3 worldNormal : TEXCOORD1;
    VIBRANCE_LOCATION(2) float3 lightDirection : TEXCOORD2;
    VIBRANCE_LOCATION(3) float2 texCoord : TEXCOORD3;
    VIBRANCE_LOCATION(4) float4 worldTangent : TEXCOORD4;
    VIBRANCE_LOCATION(5) float4 materialFactors : TEXCOORD5;
    VIBRANCE_LOCATION(6) float4 materialFactors2 : TEXCOORD6;
    VIBRANCE_LOCATION(7) float4 materialFactors3 : TEXCOORD7;
    float4 position : SV_Position;
};

#endif
