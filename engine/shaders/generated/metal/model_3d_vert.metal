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

struct type_ConstantBuffer_PushConstants
{
    float4x4 worldToClip;
    float4 normalToWorld0;
    float4 normalToWorld1;
    float4 normalToWorld2;
    float4 materialColor;
};

struct MeshVertex
{
    float3 inPosition;
    float3 inColor;
    float3 inNormal;
    float2 inTexCoord;
    float4 inTangent;
    float4 inMaterial;
    float4 inMaterial2;
    float4 inMaterial3;
};

struct MeshVaryings
{
    float3 baseColor;
    float3 worldNormal;
    float3 lightDirection;
    float2 texCoord;
    float4 worldTangent;
    float4 materialFactors;
    float4 materialFactors2;
    float4 materialFactors3;
    float4 position;
};

struct model_3d_vert_out
{
    float3 out_var_TEXCOORD0 [[user(locn0)]];
    float3 out_var_TEXCOORD1 [[user(locn1)]];
    float3 out_var_TEXCOORD2 [[user(locn2)]];
    float2 out_var_TEXCOORD3 [[user(locn3)]];
    float4 out_var_TEXCOORD4 [[user(locn4)]];
    float4 out_var_TEXCOORD5 [[user(locn5)]];
    float4 out_var_TEXCOORD6 [[user(locn6)]];
    float4 out_var_TEXCOORD7 [[user(locn7)]];
    float4 gl_Position [[position]];
};

struct model_3d_vert_in
{
    float3 in_var_TEXCOORD0 [[attribute(0)]];
    float3 in_var_TEXCOORD1 [[attribute(1)]];
    float3 in_var_TEXCOORD2 [[attribute(2)]];
    float2 in_var_TEXCOORD3 [[attribute(3)]];
    float4 in_var_TEXCOORD4 [[attribute(4)]];
    float4 in_var_TEXCOORD5 [[attribute(5)]];
    float4 in_var_TEXCOORD6 [[attribute(6)]];
    float4 in_var_TEXCOORD7 [[attribute(7)]];
};

static inline __attribute__((always_inline))
MeshVaryings src_main(thread const MeshVertex& vertex0, constant type_ConstantBuffer_PushConstants& pc)
{
    float3x3 normalToWorld = float3x3(pc.normalToWorld0.xyz, pc.normalToWorld1.xyz, pc.normalToWorld2.xyz);
    float3 light = float3(pc.normalToWorld0.w, pc.normalToWorld1.w, pc.normalToWorld2.w);
    MeshVaryings varyings;
    varyings.position = pc.worldToClip * float4(vertex0.inPosition, 1.0);
    varyings.baseColor = fast::clamp(vertex0.inColor * pc.materialColor.xyz, float3(0.0), float3(1.0));
    varyings.worldNormal = fast::normalize(normalToWorld * vertex0.inNormal);
    float3 temp_var_ternary;
    if (length(light) > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = fast::normalize(light);
    }
    else
    {
        temp_var_ternary = fast::normalize(float3(-0.3499999940395355224609375, 0.64999997615814208984375, 0.680000007152557373046875));
    }
    varyings.lightDirection = temp_var_ternary;
    varyings.texCoord = vertex0.inTexCoord;
    varyings.worldTangent = float4(fast::normalize(normalToWorld * vertex0.inTangent.xyz), vertex0.inTangent.w);
    varyings.materialFactors = vertex0.inMaterial;
    varyings.materialFactors2 = vertex0.inMaterial2;
    varyings.materialFactors3 = vertex0.inMaterial3;
    return varyings;
}

vertex model_3d_vert_out model_3d_vert(model_3d_vert_in in [[stage_in]], constant type_ConstantBuffer_PushConstants& pc [[buffer(0)]])
{
    model_3d_vert_out out = {};
    MeshVertex param_var_vertex = MeshVertex{ in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, in.in_var_TEXCOORD2, in.in_var_TEXCOORD3, in.in_var_TEXCOORD4, in.in_var_TEXCOORD5, in.in_var_TEXCOORD6, in.in_var_TEXCOORD7 };
    MeshVaryings _69 = src_main(param_var_vertex, pc);
    out.out_var_TEXCOORD0 = _69.baseColor;
    out.out_var_TEXCOORD1 = _69.worldNormal;
    out.out_var_TEXCOORD2 = _69.lightDirection;
    out.out_var_TEXCOORD3 = _69.texCoord;
    out.out_var_TEXCOORD4 = _69.worldTangent;
    out.out_var_TEXCOORD5 = _69.materialFactors;
    out.out_var_TEXCOORD6 = _69.materialFactors2;
    out.out_var_TEXCOORD7 = _69.materialFactors3;
    out.gl_Position = _69.position;
    return out;
}
