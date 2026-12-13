// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/mesh_interface.hlsli"

struct MeshVertex
{
    VIBRANCE_LOCATION(0) float3 inPosition : TEXCOORD0;
    VIBRANCE_LOCATION(1) float3 inColor : TEXCOORD1;
    VIBRANCE_LOCATION(2) float3 inNormal : TEXCOORD2;
    VIBRANCE_LOCATION(3) float2 inTexCoord : TEXCOORD3;
    VIBRANCE_LOCATION(4) float4 inTangent : TEXCOORD4;
    VIBRANCE_LOCATION(5) float4 inMaterial : TEXCOORD5;
    VIBRANCE_LOCATION(6) float4 inMaterial2 : TEXCOORD6;
    VIBRANCE_LOCATION(7) float4 inMaterial3 : TEXCOORD7;
};

MeshVaryings main(MeshVertex vertex)
{
    MeshVaryings varyings;
    float3x3 normalToWorld = float3x3(
        pc.normalToWorld0.xyz,
        pc.normalToWorld1.xyz,
        pc.normalToWorld2.xyz
    );
    float3 light = float3(pc.normalToWorld0.w, pc.normalToWorld1.w, pc.normalToWorld2.w);

    varyings.position = mul(pc.worldToClip, float4(vertex.inPosition, 1.0));
    varyings.baseColor = clamp(vertex.inColor * pc.materialColor.rgb, (float3)(0.0), (float3)(1.0));
    varyings.worldNormal = normalize(mul(vertex.inNormal, normalToWorld));
    varyings.lightDirection = length(light) > 0.0001 ? normalize(light) : normalize(float3(-0.35, 0.65, 0.68));
    varyings.texCoord = vertex.inTexCoord;
    varyings.worldTangent = float4(normalize(mul(vertex.inTangent.xyz, normalToWorld)), vertex.inTangent.w);
    varyings.materialFactors = vertex.inMaterial;
    varyings.materialFactors2 = vertex.inMaterial2;
    varyings.materialFactors3 = vertex.inMaterial3;
    return varyings;
}
