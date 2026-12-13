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

struct model_3d_frag_out
{
    float4 out_var_SV_Target0 [[color(0)]];
};

struct model_3d_frag_in
{
    float3 in_var_TEXCOORD0 [[user(locn0)]];
    float3 in_var_TEXCOORD1 [[user(locn1)]];
    float3 in_var_TEXCOORD2 [[user(locn2)]];
    float2 in_var_TEXCOORD3 [[user(locn3)]];
    float4 in_var_TEXCOORD4 [[user(locn4)]];
    float4 in_var_TEXCOORD5 [[user(locn5)]];
    float4 in_var_TEXCOORD6 [[user(locn6)]];
    float4 in_var_TEXCOORD7 [[user(locn7)]];
};

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread float3& color)
{
    color = precise::max(color, float3(0.0));
    float3 lower = color * 12.9200000762939453125;
    float3 higher = (powr(color, float3(0.4166666567325592041015625)) * 1.05499994754791259765625) - float3(0.054999999701976776123046875);
    return select(higher, lower, color <= float3(0.003130800090730190277099609375));
}

static inline __attribute__((always_inline))
float4 src_main(thread const MeshVaryings& _input, constant type_ConstantBuffer_PushConstants& pc, texture2d<float> baseColorTexture, sampler baseColorTextureSampler, texture2d<float> normalTexture, sampler normalTextureSampler, texture2d<float> metallicRoughnessTexture, sampler metallicRoughnessTextureSampler, texture2d<float> occlusionTexture, sampler occlusionTextureSampler, texture2d<float> emissiveTexture, sampler emissiveTextureSampler)
{
    float4 textureColor = baseColorTexture.sample(baseColorTextureSampler, _input.texCoord);
    float componentAlpha = fast::clamp(pc.materialColor.w, 0.0, 1.0);
    float materialAlpha = textureColor.w * fast::clamp(_input.materialFactors.w, 0.0, 1.0);
    float alphaMode = _input.materialFactors3.x;
    float alphaCutoff = fast::clamp(_input.materialFactors3.y, 0.0, 1.0);
    bool temp_var_logical = false;
    if (alphaMode > 0.5)
    {
        temp_var_logical = alphaMode < 1.5;
    }
    bool temp_var_logical_1 = false;
    if (temp_var_logical)
    {
        temp_var_logical_1 = materialAlpha < alphaCutoff;
    }
    if (temp_var_logical_1)
    {
        discard_fragment();
    }
    float temp_var_ternary;
    if (alphaMode > 1.5)
    {
        temp_var_ternary = materialAlpha * componentAlpha;
    }
    else
    {
        temp_var_ternary = componentAlpha;
    }
    float outputAlpha = temp_var_ternary;
    float3 texturedBaseColor = fast::clamp(_input.baseColor * textureColor.xyz, float3(0.0), float3(1.0));
    float3 normal = fast::normalize(_input.worldNormal);
    float3 tangent = _input.worldTangent.xyz - (normal * dot(normal, _input.worldTangent.xyz));
    if (dot(tangent, tangent) > 9.9999997473787516355514526367188e-05)
    {
        tangent = fast::normalize(tangent);
        float3 bitangent = fast::normalize(cross(normal, tangent) * _input.worldTangent.w);
        float3 tangentNormal = (normalTexture.sample(normalTextureSampler, _input.texCoord).xyz * 2.0) - float3(1.0);
        float2 _278 = tangentNormal.xy * precise::max(_input.materialFactors.z, 0.0);
        tangentNormal = float3(_278.x, _278.y, tangentNormal.z);
        tangentNormal = fast::normalize(tangentNormal);
        normal = fast::normalize(float3x3(tangent, bitangent, normal) * tangentNormal);
    }
    float4 metallicRoughness = metallicRoughnessTexture.sample(metallicRoughnessTextureSampler, _input.texCoord);
    float metallic = fast::clamp(_input.materialFactors.x * metallicRoughness.z, 0.0, 1.0);
    float roughness = fast::clamp(_input.materialFactors.y * metallicRoughness.y, 0.039999999105930328369140625, 1.0);
    float occlusion = mix(1.0, occlusionTexture.sample(occlusionTextureSampler, _input.texCoord).x, fast::clamp(_input.materialFactors2.x, 0.0, 1.0));
    float3 emissive = emissiveTexture.sample(emissiveTextureSampler, _input.texCoord).xyz * precise::max(_input.materialFactors2.yzw, float3(0.0));
    float3 sunDirection = fast::normalize(_input.lightDirection);
    float3 skyDirection = float3(0.0, 1.0, 0.0);
    float3 view = float3(0.0, 0.0, 1.0);
    float3 halfVector = fast::normalize(sunDirection + view);
    float sunDiffuse = precise::max(dot(normal, sunDirection), 0.0);
    float wrappedSun = fast::clamp((sunDiffuse * 0.920000016689300537109375) + 0.07999999821186065673828125, 0.0, 1.0);
    float skyFacing = fast::clamp((dot(normal, skyDirection) * 0.5) + 0.5, 0.0, 1.0);
    float nDotV = precise::max(dot(normal, view), 0.0);
    float vDotH = precise::max(dot(view, halfVector), 0.0);
    float rimFacing = powr(1.0 - nDotV, 2.25);
    float specularPower = mix(128.0, 12.0, roughness);
    float sunSpecular = powr(precise::max(dot(normal, halfVector), 0.0), specularPower);
    float3 sunColor = float3(1.0, 0.920000016689300537109375, 0.7799999713897705078125);
    float3 skyColor = float3(0.519999980926513671875, 0.63999998569488525390625, 0.819999992847442626953125);
    float3 groundColor = float3(0.1599999964237213134765625, 0.1500000059604644775390625, 0.14000000059604644775390625);
    float3 dielectricF0 = float3(0.039999999105930328369140625);
    float3 f0 = mix(dielectricF0, texturedBaseColor, float3(metallic));
    float3 fresnel = f0 + ((float3(1.0) - f0) * powr(1.0 - vDotH, 5.0));
    float3 diffuseColor = texturedBaseColor * mix(1.0, 0.3400000035762786865234375, metallic);
    float3 ambientColor = mix(groundColor, skyColor, float3(skyFacing));
    float3 displayLift = mix(float3(0.054999999701976776123046875, 0.064999997615814208984375, 0.07500000298023223876953125), texturedBaseColor, float3(0.86000001430511474609375));
    float3 ambientTerm = ((displayLift * ambientColor) * 0.540000021457672119140625) * occlusion;
    float3 diffuseTerm = ((diffuseColor * sunColor) * wrappedSun) * 0.89999997615814208984375;
    float3 bounceTerm = ((texturedBaseColor * groundColor) * (1.0 - skyFacing)) * 0.1599999964237213134765625;
    float3 specularTerm = ((((fresnel + float3(0.0350000001490116119384765625)) * sunColor) * sunSpecular) * mix(0.63999998569488525390625, 0.20000000298023223876953125, roughness)) * (0.3499999940395355224609375 + (0.64999997615814208984375 * nDotV));
    float3 rimTerm = (((skyColor * 0.180000007152557373046875) + (texturedBaseColor * 0.100000001490116119384765625)) * rimFacing) * mix(1.0, 0.550000011920928955078125, metallic);
    float3 litColor = fast::clamp(((((ambientTerm + diffuseTerm) + bounceTerm) + specularTerm) + rimTerm) + emissive, float3(0.0), float3(1.0));
    float3 param_var_color = litColor;
    float3 _454 = linear_to_srgb(param_var_color);
    return float4(_454, outputAlpha);
}

fragment model_3d_frag_out model_3d_frag(model_3d_frag_in in [[stage_in]], constant type_ConstantBuffer_PushConstants& pc [[buffer(0)]], texture2d<float> baseColorTexture [[texture(0)]], texture2d<float> normalTexture [[texture(1)]], texture2d<float> metallicRoughnessTexture [[texture(2)]], texture2d<float> occlusionTexture [[texture(3)]], texture2d<float> emissiveTexture [[texture(4)]], sampler baseColorTextureSampler [[sampler(0)]], sampler normalTextureSampler [[sampler(1)]], sampler metallicRoughnessTextureSampler [[sampler(2)]], sampler occlusionTextureSampler [[sampler(3)]], sampler emissiveTextureSampler [[sampler(4)]], float4 gl_FragCoord [[position]])
{
    model_3d_frag_out out = {};
    MeshVaryings param_var_input = MeshVaryings{ in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, in.in_var_TEXCOORD2, in.in_var_TEXCOORD3, in.in_var_TEXCOORD4, in.in_var_TEXCOORD5, in.in_var_TEXCOORD6, in.in_var_TEXCOORD7, gl_FragCoord };
    float4 _118 = src_main(param_var_input, pc, baseColorTexture, baseColorTextureSampler, normalTexture, normalTextureSampler, metallicRoughnessTexture, metallicRoughnessTextureSampler, occlusionTexture, occlusionTextureSampler, emissiveTexture, emissiveTextureSampler);
    out.out_var_SV_Target0 = _118;
    return out;
}
