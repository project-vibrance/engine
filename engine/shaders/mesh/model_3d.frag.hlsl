// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/mesh_interface.hlsli"

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> baseColorTexture : register(t0, space0);
VIBRANCE_METAL_TEXTURE(0) VIBRANCE_COMBINED_SAMPLER SamplerState baseColorTextureSampler : register(s0, space0);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> normalTexture : register(t1, space0);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_COMBINED_SAMPLER SamplerState normalTextureSampler : register(s1, space0);
VIBRANCE_METAL_TEXTURE(2) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> metallicRoughnessTexture : register(t2, space0);
VIBRANCE_METAL_TEXTURE(2) VIBRANCE_COMBINED_SAMPLER SamplerState metallicRoughnessTextureSampler : register(s2, space0);
VIBRANCE_METAL_TEXTURE(3) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> occlusionTexture : register(t3, space0);
VIBRANCE_METAL_TEXTURE(3) VIBRANCE_COMBINED_SAMPLER SamplerState occlusionTextureSampler : register(s3, space0);
VIBRANCE_METAL_TEXTURE(4) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> emissiveTexture : register(t4, space0);
VIBRANCE_METAL_TEXTURE(4) VIBRANCE_COMBINED_SAMPLER SamplerState emissiveTextureSampler : register(s4, space0);

float3 linear_to_srgb(float3 color)
{
    color = max(color, (float3)(0.0));
    float3 lower = color * 12.92;
    float3 higher = 1.055 * pow(color, (float3)(1.0 / 2.4)) - 0.055;
    return select(color <= (float3)(0.0031308), lower, higher);
}

float4 main(MeshVaryings input) : SV_Target0
{
    float4 textureColor = baseColorTexture.Sample(baseColorTextureSampler, input.texCoord);
    float componentAlpha = clamp(pc.materialColor.a, 0.0, 1.0);
    float materialAlpha = textureColor.a * clamp(input.materialFactors.w, 0.0, 1.0);
    float alphaMode = input.materialFactors3.x;
    float alphaCutoff = clamp(input.materialFactors3.y, 0.0, 1.0);
    if (alphaMode > 0.5 && alphaMode < 1.5 && materialAlpha < alphaCutoff) {
        discard;
    }
    float outputAlpha = alphaMode > 1.5 ? materialAlpha * componentAlpha : componentAlpha;

    float3 texturedBaseColor = clamp(input.baseColor * textureColor.rgb, (float3)(0.0), (float3)(1.0));

    float3 normal = normalize(input.worldNormal);
    float3 tangent = input.worldTangent.xyz - normal * dot(normal, input.worldTangent.xyz);
    if (dot(tangent, tangent) > 0.0001) {
        tangent = normalize(tangent);
        float3 bitangent = normalize(cross(normal, tangent) * input.worldTangent.w);
        float3 tangentNormal = normalTexture.Sample(normalTextureSampler, input.texCoord).xyz * 2.0 - 1.0;
        tangentNormal.xy *= max(input.materialFactors.z, 0.0);
        tangentNormal = normalize(tangentNormal);
        normal = normalize(mul(tangentNormal, float3x3(tangent, bitangent, normal)));
    }

    float4 metallicRoughness = metallicRoughnessTexture.Sample(metallicRoughnessTextureSampler, input.texCoord);
    float metallic = clamp(input.materialFactors.x * metallicRoughness.b, 0.0, 1.0);
    float roughness = clamp(input.materialFactors.y * metallicRoughness.g, 0.04, 1.0);
    float occlusion = lerp(1.0, occlusionTexture.Sample(occlusionTextureSampler, input.texCoord).r, clamp(input.materialFactors2.x, 0.0, 1.0));
    float3 emissive = emissiveTexture.Sample(emissiveTextureSampler, input.texCoord).rgb * max(input.materialFactors2.yzw, (float3)(0.0));

    float3 sunDirection = normalize(input.lightDirection);
    float3 skyDirection = float3(0.0, 1.0, 0.0);
    float3 view = float3(0.0, 0.0, 1.0);
    float3 halfVector = normalize(sunDirection + view);

    float sunDiffuse = max(dot(normal, sunDirection), 0.0);
    float wrappedSun = clamp(sunDiffuse * 0.92 + 0.08, 0.0, 1.0);
    float skyFacing = clamp(dot(normal, skyDirection) * 0.5 + 0.5, 0.0, 1.0);
    float nDotV = max(dot(normal, view), 0.0);
    float vDotH = max(dot(view, halfVector), 0.0);
    float rimFacing = pow(1.0 - nDotV, 2.25);
    float specularPower = lerp(128.0, 12.0, roughness);
    float sunSpecular = pow(max(dot(normal, halfVector), 0.0), specularPower);

    float3 sunColor = float3(1.0, 0.92, 0.78);
    float3 skyColor = float3(0.52, 0.64, 0.82);
    float3 groundColor = float3(0.16, 0.15, 0.14);
    float3 dielectricF0 = (float3)(0.04);
    float3 f0 = lerp(dielectricF0, texturedBaseColor, metallic);
    float3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
    float3 diffuseColor = texturedBaseColor * lerp(1.0, 0.34, metallic);
    float3 ambientColor = lerp(groundColor, skyColor, skyFacing);
    float3 displayLift = lerp(float3(0.055, 0.065, 0.075), texturedBaseColor, 0.86);

    float3 ambientTerm = displayLift * ambientColor * 0.54 * occlusion;
    float3 diffuseTerm = diffuseColor * sunColor * wrappedSun * 0.90;
    float3 bounceTerm = texturedBaseColor * groundColor * (1.0 - skyFacing) * 0.16;
    float3 specularTerm = (fresnel + (float3)(0.035)) * sunColor * sunSpecular * lerp(0.64, 0.20, roughness) * (0.35 + 0.65 * nDotV);
    float3 rimTerm = (skyColor * 0.18 + texturedBaseColor * 0.10) * rimFacing * lerp(1.0, 0.55, metallic);

    float3 litColor = clamp(ambientTerm + diffuseTerm + bounceTerm + specularTerm + rimTerm + emissive, (float3)(0.0), (float3)(1.0));
    return float4(linear_to_srgb(litColor), outputAlpha);
}
