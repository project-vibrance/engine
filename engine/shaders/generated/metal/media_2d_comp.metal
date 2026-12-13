// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#if __METAL_VERSION__ >= 230
#include <metal_raytracing>
using namespace metal::raytracing;
#endif

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct type_ConstantBuffer_Renderer2DConstants
{
    float4 rect;
    float4 uvRect;
    float4 color0;
    float4 color1;
    float4 color2;
    float4 effect0;
    float4 effect1;
    uint4 data;
};

struct SurfacePoint
{
    short inside;
    float2 uv;
};

static inline __attribute__((always_inline))
int2 dispatch_origin(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> (16u & 31u)) & 65535u));
}

static inline __attribute__((always_inline))
bool media_premultiplied_alpha(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    return (pc.data.y & 4194304u) != 0u;
}

static inline __attribute__((always_inline))
float2 media_mip_size(thread const uint& level0, texture2d<float> mediaTexture)
{
    uint2 _2458 = uint2(mediaTexture.get_width(level0), mediaTexture.get_height(level0));
    uint2 size;
    size.x = _2458.x;
    size.y = _2458.y;
    uint levels = uint(mediaTexture.get_num_mip_levels());
    return float2(size);
}

static inline __attribute__((always_inline))
int media_mip_levels(texture2d<float> mediaTexture)
{
    uint2 _2471 = uint2(mediaTexture.get_width(0u), mediaTexture.get_height(0u));
    uint2 size;
    size.x = _2471.x;
    size.y = _2471.y;
    uint levels = uint(mediaTexture.get_num_mip_levels());
    return int(levels);
}

static inline __attribute__((always_inline))
float media_texture_lod(texture2d<float> mediaTexture, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint param_var_level = 0u;
    float2 sourceSize = media_mip_size(param_var_level, mediaTexture);
    float2 visibleSourceSize = abs(pc.uvRect.zw - pc.uvRect.xy) * sourceSize;
    float2 texelsPerScreenPixel = visibleSourceSize / precise::max(pc.rect.zw, float2(1.0));
    float footprint = precise::max(texelsPerScreenPixel.x, texelsPerScreenPixel.y);
    float maximumLod = float(max((media_mip_levels(mediaTexture) - 1), 0));
    return fast::clamp(log2(precise::max(footprint, 1.0)), 0.0, maximumLod);
}

static inline __attribute__((always_inline))
float4 sample_media_texture_linear(thread const float2& uv, texture2d<float> mediaTexture, sampler mediaTextureSampler, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    return mediaTexture.sample(mediaTextureSampler, uv, level(media_texture_lod(mediaTexture, pc)));
}

static inline __attribute__((always_inline))
float4 sample_media_blur_horizontal(thread const float2& samplePoint, texture2d<float> mediaTexture, sampler mediaTextureSampler, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    int radius = clamp(int(rint(pc.effect0.z)), 0, 32);
    int _397 = max(1, (radius / 6));
    float sigma = precise::max(float(radius) * 0.5, 1.0);
    float2 localUv = fast::clamp((samplePoint - pc.rect.xy) / precise::max(pc.rect.zw, float2(1.0)), float2(0.0), float2(1.0));
    float2 uv = mix(pc.uvRect.xy, pc.uvRect.zw, localUv);
    float2 uvPerScreenPixel = abs(pc.uvRect.zw - pc.uvRect.xy) / precise::max(pc.rect.zw, float2(1.0));
    float2 uvMin = precise::min(pc.uvRect.xy, pc.uvRect.zw);
    float2 uvMax = precise::max(pc.uvRect.xy, pc.uvRect.zw);
    bool premultiplied = media_premultiplied_alpha(pc);
    float3 weightedRgb = float3(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;
    int _451 = -radius;
    float3 temp_var_ternary;
    for (int stepSize = _397, x = _451; x <= radius; x += stepSize)
    {
        float weight = exp((-float(x * x)) / ((2.0 * sigma) * sigma));
        float2 sampleUv = fast::clamp(uv + (float2(float(x), 0.0) * uvPerScreenPixel), uvMin, uvMax);
        float2 param_var_uv = sampleUv;
        float4 sampleColor = sample_media_texture_linear(param_var_uv, mediaTexture, mediaTextureSampler, pc);
        if (premultiplied)
        {
            temp_var_ternary = sampleColor.xyz;
        }
        else
        {
            temp_var_ternary = sampleColor.xyz * sampleColor.w;
        }
        weightedRgb += (temp_var_ternary * weight);
        weightedAlpha += (sampleColor.w * weight);
        weightSum += weight;
    }
    return float4(weightedRgb / float3(precise::max(weightSum, 9.9999997473787516355514526367188e-05)), weightedAlpha / precise::max(weightSum, 9.9999997473787516355514526367188e-05));
}

static inline __attribute__((always_inline))
float media_black_background_factor(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float temp_var_ternary;
    if ((pc.data.y & 16384u) != 0u)
    {
        temp_var_ternary = 1.0;
    }
    else
    {
        temp_var_ternary = 0.0;
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
SurfacePoint make_surface_point(thread const bool& inside, thread const float2& uv)
{
    SurfacePoint samplePoint;
    samplePoint.inside = short(inside);
    samplePoint.uv = uv;
    return samplePoint;
}

static inline __attribute__((always_inline))
float3 project_surface_corner(thread const float2& uv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float3 p = float3((uv - float2(0.5)) * pc.rect.zw, 0.0);
    float pitchCos = cos(pc.effect1.y);
    float pitchSin = sin(pc.effect1.y);
    p = float3(p.x, (p.y * pitchCos) - (p.z * pitchSin), (p.y * pitchSin) + (p.z * pitchCos));
    float yawCos = cos(pc.effect1.z);
    float yawSin = sin(pc.effect1.z);
    p = float3((p.x * yawCos) + (p.z * yawSin), p.y, ((-p.x) * yawSin) + (p.z * yawCos));
    float perspective = precise::max(pc.effect1.w, 0.0);
    float q = 1.0;
    if (perspective > 0.001000000047497451305389404296875)
    {
        float cameraDistance = precise::max(precise::min(pc.rect.z, pc.rect.w), 1.0) / perspective;
        q = cameraDistance / precise::max(cameraDistance + p.z, 1.0);
    }
    float2 projected = p.xy * q;
    float zCos = cos(pc.effect1.x);
    float zSin = sin(pc.effect1.x);
    projected = float2((projected.x * zCos) - (projected.y * zSin), (projected.x * zSin) + (projected.y * zCos));
    return float3((pc.rect.xy + (pc.rect.zw * 0.5)) + projected, q);
}

static inline __attribute__((always_inline))
float3 barycentric_coords(thread const float2& p, thread const float2& a, thread const float2& b, thread const float2& c)
{
    float2 v0 = b - a;
    float2 v1 = c - a;
    float2 v2 = p - a;
    float denom = (v0.x * v1.y) - (v1.x * v0.y);
    if (abs(denom) <= 9.9999997473787516355514526367188e-05)
    {
        return float3(-1.0);
    }
    float v = ((v2.x * v1.y) - (v1.x * v2.y)) / denom;
    float w = ((v0.x * v2.y) - (v2.x * v0.y)) / denom;
    return float3((1.0 - v) - w, v, w);
}

static inline __attribute__((always_inline))
bool barycentric_inside(thread const float3& bary)
{
    bool temp_var_logical = false;
    if (bary.x >= (-0.001000000047497451305389404296875))
    {
        temp_var_logical = bary.y >= (-0.001000000047497451305389404296875);
    }
    bool temp_var_logical_1 = false;
    if (temp_var_logical)
    {
        temp_var_logical_1 = bary.z >= (-0.001000000047497451305389404296875);
    }
    return temp_var_logical_1;
}

static inline __attribute__((always_inline))
float2 perspective_uv(thread const float3& bary, thread const float2& uv0, thread const float2& uv1, thread const float2& uv2, thread const float& q0, thread const float& q1, thread const float& q2)
{
    float denom = precise::max(((bary.x * q0) + (bary.y * q1)) + (bary.z * q2), 9.9999997473787516355514526367188e-05);
    return ((((uv0 * bary.x) * q0) + ((uv1 * bary.y) * q1)) + ((uv2 * bary.z) * q2)) / float2(denom);
}

static inline __attribute__((always_inline))
SurfacePoint surface_point_for_pixel(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 4096u) == 0u)
    {
        bool param_var_inside = true;
        float2 param_var_uv = (pixel - pc.rect.xy) / precise::max(pc.rect.zw, float2(1.0));
        return make_surface_point(param_var_inside, param_var_uv);
    }
    float2 param_var_uv_1 = float2(0.0);
    float3 p00 = project_surface_corner(param_var_uv_1, pc);
    float2 param_var_uv_2 = float2(1.0, 0.0);
    float3 p10 = project_surface_corner(param_var_uv_2, pc);
    float2 param_var_uv_3 = float2(1.0);
    float3 p11 = project_surface_corner(param_var_uv_3, pc);
    float2 param_var_uv_4 = float2(0.0, 1.0);
    float3 p01 = project_surface_corner(param_var_uv_4, pc);
    float2 param_var_p = pixel;
    float2 param_var_a = p00.xy;
    float2 param_var_b = p10.xy;
    float2 param_var_c = p11.xy;
    float3 tri0 = barycentric_coords(param_var_p, param_var_a, param_var_b, param_var_c);
    float3 param_var_bary = tri0;
    if (barycentric_inside(param_var_bary))
    {
        float3 param_var_bary_1 = tri0;
        float2 param_var_uv0 = float2(0.0);
        float2 param_var_uv1 = float2(1.0, 0.0);
        float2 param_var_uv2 = float2(1.0);
        float param_var_q0 = p00.z;
        float param_var_q1 = p10.z;
        float param_var_q2 = p11.z;
        float2 uv = perspective_uv(param_var_bary_1, param_var_uv0, param_var_uv1, param_var_uv2, param_var_q0, param_var_q1, param_var_q2);
        bool param_var_inside_1 = true;
        float2 param_var_uv_5 = uv;
        return make_surface_point(param_var_inside_1, param_var_uv_5);
    }
    float2 param_var_p_1 = pixel;
    float2 param_var_a_1 = p00.xy;
    float2 param_var_b_1 = p11.xy;
    float2 param_var_c_1 = p01.xy;
    float3 tri1 = barycentric_coords(param_var_p_1, param_var_a_1, param_var_b_1, param_var_c_1);
    float3 param_var_bary_2 = tri1;
    if (barycentric_inside(param_var_bary_2))
    {
        float3 param_var_bary_3 = tri1;
        float2 param_var_uv0_1 = float2(0.0);
        float2 param_var_uv1_1 = float2(1.0);
        float2 param_var_uv2_1 = float2(0.0, 1.0);
        float param_var_q0_1 = p00.z;
        float param_var_q1_1 = p11.z;
        float param_var_q2_1 = p01.z;
        float2 uv_1 = perspective_uv(param_var_bary_3, param_var_uv0_1, param_var_uv1_1, param_var_uv2_1, param_var_q0_1, param_var_q1_1, param_var_q2_1);
        bool param_var_inside_2 = true;
        float2 param_var_uv_6 = uv_1;
        return make_surface_point(param_var_inside_2, param_var_uv_6);
    }
    bool param_var_inside_3 = false;
    float2 param_var_uv_7 = float2(0.0);
    return make_surface_point(param_var_inside_3, param_var_uv_7);
}

static inline __attribute__((always_inline))
float sd_rounded_box(thread const float2& p, thread const float2& halfSize, thread const float& radius)
{
    float2 q = abs(p) - precise::max(halfSize - float2(radius), float2(0.0));
    return (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
}

static inline __attribute__((always_inline))
float sd_squircle_box(thread const float2& p, thread const float2& halfSize, thread const float& radius, thread const float& amount, thread const float& power)
{
    float safeRadius = fast::clamp(radius, 0.0, precise::min(halfSize.x, halfSize.y));
    float2 q = abs(p) - precise::max(halfSize - float2(safeRadius), float2(0.0));
    float2 outside = precise::max(q, float2(0.0));
    float roundedNorm = length(outside);
    if (amount <= 0.0)
    {
        return (roundedNorm + precise::min(precise::max(q.x, q.y), 0.0)) - safeRadius;
    }
    float cornerPower = mix(2.0, fast::clamp(power, 2.0, 5.0), fast::clamp(amount, 0.0, 1.0));
    bool temp_var_logical = true;
    if (!(outside.x == 0.0))
    {
        temp_var_logical = outside.y == 0.0;
    }
    float temp_var_ternary;
    if (temp_var_logical)
    {
        temp_var_ternary = outside.x + outside.y;
    }
    else
    {
        temp_var_ternary = powr(powr(outside.x, cornerPower) + powr(outside.y, cornerPower), 1.0 / cornerPower);
    }
    float squircleNorm = temp_var_ternary;
    return (mix(roundedNorm, squircleNorm, fast::clamp(amount, 0.0, 1.0)) + precise::min(precise::max(q.x, q.y), 0.0)) - safeRadius;
}

static inline __attribute__((always_inline))
float rounded_rect_mask(thread const float2& p, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float radius = fast::clamp(pc.effect0.x, 0.0, precise::min(pc.rect.z, pc.rect.w) * 0.5);
    float softness = precise::max(pc.effect0.y, 0.0);
    float2 halfSize = pc.rect.zw * 0.5;
    float2 local = p - (pc.rect.xy + halfSize);
    float2 q = abs(local) - (halfSize - float2(radius));
    float distanceToEdge = (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
    if (softness <= 0.001000000047497451305389404296875)
    {
        float temp_var_ternary;
        if (distanceToEdge <= 0.0)
        {
            temp_var_ternary = 1.0;
        }
        else
        {
            temp_var_ternary = 0.0;
        }
        return temp_var_ternary;
    }
    return 1.0 - smoothstep(-softness, softness, distanceToEdge);
}

static inline __attribute__((always_inline))
float media_primitive_mask(thread const float2& p, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint primitive = pc.data.x & 15u;
    if (primitive == 1u)
    {
        return ((step(pc.rect.x, p.x) * step(pc.rect.y, p.y)) * step(p.x, pc.rect.x + pc.rect.z)) * step(p.y, pc.rect.y + pc.rect.w);
    }
    if (primitive == 10u)
    {
        float barWidth = precise::max(pc.color2.z, 0.0);
        float gap = precise::max(pc.color2.w, 0.0);
        float stride = barWidth + gap;
        bool temp_var_logical = true;
        if (!(barWidth <= 0.0))
        {
            temp_var_logical = stride <= 0.0;
        }
        if (temp_var_logical)
        {
            return 0.0;
        }
        float localX = p.x - pc.rect.x;
        int barIndex = int(floor(localX / stride));
        bool temp_var_logical_1 = true;
        if (!(barIndex < 0))
        {
            temp_var_logical_1 = barIndex >= 6;
        }
        if (temp_var_logical_1)
        {
            return 0.0;
        }
        float barLeft = float(barIndex) * stride;
        bool temp_var_logical_2 = true;
        if (!(localX < barLeft))
        {
            temp_var_logical_2 = localX > (barLeft + barWidth);
        }
        if (temp_var_logical_2)
        {
            return 0.0;
        }
        float temp_var_ternary;
        if (barIndex < 4)
        {
            temp_var_ternary = pc.color1[uint(barIndex)];
        }
        else
        {
            temp_var_ternary = pc.color2[uint(barIndex - 4)];
        }
        float barHeight = temp_var_ternary;
        float2 barHalfSize = precise::max(float2(barWidth, barHeight) * 0.5, float2(0.5));
        float2 barCenter = float2((pc.rect.x + barLeft) + (barWidth * 0.5), pc.rect.y + (pc.rect.w * 0.5));
        float2 param_var_p = p - barCenter;
        float2 param_var_halfSize = barHalfSize;
        float param_var_radius = precise::min(barHalfSize.x, barHalfSize.y);
        float sdf = sd_rounded_box(param_var_p, param_var_halfSize, param_var_radius);
        return 1.0 - smoothstep(-0.75, 0.0, sdf);
    }
    float2 halfSize = precise::max(pc.rect.zw * 0.5, float2(0.5));
    float2 local = p - (pc.rect.xy + halfSize);
    float softness = precise::max(pc.effect0.y, 0.0);
    float sdf_1;
    if (primitive == 3u)
    {
        float2 q = local / halfSize;
        sdf_1 = (length(q) - 1.0) * precise::min(halfSize.x, halfSize.y);
    }
    else
    {
        if (primitive == 6u)
        {
            float radius = fast::clamp(pc.effect0.x, 0.0, precise::min(halfSize.x, halfSize.y));
            float2 param_var_p_1 = local;
            float2 param_var_halfSize_1 = halfSize;
            float param_var_radius_1 = radius;
            float param_var_amount = 1.0;
            float param_var_power = 5.0;
            sdf_1 = sd_squircle_box(param_var_p_1, param_var_halfSize_1, param_var_radius_1, param_var_amount, param_var_power);
        }
        else
        {
            float2 param_var_p_2 = p;
            return rounded_rect_mask(param_var_p_2, pc);
        }
    }
    if (softness <= 0.001000000047497451305389404296875)
    {
        float temp_var_ternary_1;
        if (sdf_1 <= 0.0)
        {
            temp_var_ternary_1 = 1.0;
        }
        else
        {
            temp_var_ternary_1 = 0.0;
        }
        return temp_var_ternary_1;
    }
    return 1.0 - smoothstep(0.0, softness, sdf_1);
}

static inline __attribute__((always_inline))
float4 decode_notched_mask_params(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint _packed = uint(precise::max(pc.color2.z, 0.0) + 0.5);
    float squircleAmount = float(_packed & 15u) / 15.0;
    float squirclePower = 2.0 + ((float((_packed >> (4u & 31u)) & 15u) / 15.0) * 3.0);
    float notchAmount = float((_packed >> (8u & 31u)) & 15u) / 15.0;
    return float4(squircleAmount, squirclePower, notchAmount, pc.color2.w);
}

static inline __attribute__((always_inline))
float notch_flare_size(thread const float2& size, thread const float& amount, thread const float& depth)
{
    float morphThreshold = 0.85000002384185791015625;
    float progress = fast::clamp((fast::clamp(amount, 0.0, 1.0) - morphThreshold) / (1.0 - morphThreshold), 0.0, 1.0);
    float temp_var_ternary;
    if (depth > 0.5)
    {
        temp_var_ternary = depth;
    }
    else
    {
        temp_var_ternary = fast::clamp(size.y * 0.62000000476837158203125, 0.0, 92.0);
    }
    float depthTarget = temp_var_ternary;
    float flareTarget = fast::clamp(depthTarget * 0.180000007152557373046875, 0.0, size.y * 0.5);
    float sizeRatio = fast::clamp((size.y * 0.5) / precise::max(flareTarget, 0.001000000047497451305389404296875), 0.0, 1.0);
    float flareT = sizeRatio * progress;
    return (flareTarget * flareT) * flareT;
}

static inline __attribute__((always_inline))
float corner_radius_for(thread const float2& p, thread const float4& radii)
{
    if (p.y < 0.0)
    {
        float temp_var_ternary;
        if (p.x < 0.0)
        {
            temp_var_ternary = radii.x;
        }
        else
        {
            temp_var_ternary = radii.y;
        }
        return temp_var_ternary;
    }
    float temp_var_ternary_1;
    if (p.x < 0.0)
    {
        temp_var_ternary_1 = radii.w;
    }
    else
    {
        temp_var_ternary_1 = radii.z;
    }
    return temp_var_ternary_1;
}

static inline __attribute__((always_inline))
float sd_squircle_box_corners(thread const float2& p, thread const float2& halfSize, thread const float4& radii, thread const float& amount, thread const float& power)
{
    float2 param_var_p = p;
    float4 param_var_radii = radii;
    float safeRadius = fast::clamp(corner_radius_for(param_var_p, param_var_radii), 0.0, precise::min(halfSize.x, halfSize.y));
    float2 q = abs(p) - precise::max(halfSize - float2(safeRadius), float2(0.0));
    float2 outside = precise::max(q, float2(0.0));
    float roundedNorm = length(outside);
    if (amount <= 0.0)
    {
        return (roundedNorm + precise::min(precise::max(q.x, q.y), 0.0)) - safeRadius;
    }
    float cornerPower = mix(2.0, fast::clamp(power, 2.0, 5.0), fast::clamp(amount, 0.0, 1.0));
    bool temp_var_logical = true;
    if (!(outside.x == 0.0))
    {
        temp_var_logical = outside.y == 0.0;
    }
    float temp_var_ternary;
    if (temp_var_logical)
    {
        temp_var_ternary = outside.x + outside.y;
    }
    else
    {
        temp_var_ternary = powr(powr(outside.x, cornerPower) + powr(outside.y, cornerPower), 1.0 / cornerPower);
    }
    float squircleNorm = temp_var_ternary;
    return (mix(roundedNorm, squircleNorm, fast::clamp(amount, 0.0, 1.0)) + precise::min(precise::max(q.x, q.y), 0.0)) - safeRadius;
}

static inline __attribute__((always_inline))
float sd_box(thread const float2& p, thread const float2& halfSize)
{
    float2 q = abs(p) - halfSize;
    return length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0);
}

static inline __attribute__((always_inline))
float sd_dynamic_notch(thread const float2& p, thread const float2& halfSize, thread const float& radius, thread const float& amount, thread const float& squircleAmount, thread const float& power, thread const float& depth)
{
    float morphThreshold = 0.85000002384185791015625;
    float topRadius = radius * fast::clamp(1.0 - (fast::clamp(amount, 0.0, 1.0) / morphThreshold), 0.0, 1.0);
    float2 param_var_size = halfSize * 2.0;
    float param_var_amount = amount;
    float param_var_depth = depth;
    float flare = notch_flare_size(param_var_size, param_var_amount, param_var_depth);
    float bottomRadius = fast::clamp(radius, 0.0, precise::min(halfSize.x, halfSize.y));
    float2 param_var_p = p;
    float2 param_var_halfSize = halfSize;
    float4 param_var_radii = float4(topRadius, topRadius, bottomRadius, bottomRadius);
    float param_var_amount_1 = precise::max(squircleAmount, fast::clamp(amount, 0.0, 1.0));
    float param_var_power = power;
    float body = sd_squircle_box_corners(param_var_p, param_var_halfSize, param_var_radii, param_var_amount_1, param_var_power);
    if (flare <= 0.0500000007450580596923828125)
    {
        return body;
    }
    float2 topCenter = float2(0.0, (-halfSize.y) + (flare * 0.5));
    float2 param_var_p_1 = p - topCenter;
    float2 param_var_halfSize_1 = float2(halfSize.x + flare, flare * 0.5);
    float topBar = sd_box(param_var_p_1, param_var_halfSize_1);
    float leftCutout = length(p - float2((-halfSize.x) - flare, (-halfSize.y) + flare)) - flare;
    float rightCutout = length(p - float2(halfSize.x + flare, (-halfSize.y) + flare)) - flare;
    float topFlares = precise::max(topBar, precise::max(-leftCutout, -rightCutout));
    return precise::min(body, topFlares);
}

static inline __attribute__((always_inline))
float sd_notched_squircle(thread const float2& pixel, thread const float4& rect, thread const float& cornerRadius, thread const float& squircleAmount, thread const float& squirclePower, thread const float& notchAmount, thread const float& notchDepth)
{
    float2 size = precise::max(rect.zw, float2(1.0));
    float2 halfSize = precise::max(size * 0.5, float2(0.5));
    float2 center = rect.xy + halfSize;
    float radius = fast::clamp(cornerRadius, 0.0, precise::min(halfSize.x, halfSize.y));
    float amount = fast::clamp(notchAmount, 0.0, 1.0);
    if (amount <= 0.00999999977648258209228515625)
    {
        float2 param_var_p = pixel - center;
        float2 param_var_halfSize = halfSize;
        float param_var_radius = radius;
        float param_var_amount = squircleAmount;
        float param_var_power = squirclePower;
        return sd_squircle_box(param_var_p, param_var_halfSize, param_var_radius, param_var_amount, param_var_power);
    }
    float2 param_var_p_1 = pixel - center;
    float2 param_var_halfSize_1 = halfSize;
    float param_var_radius_1 = radius;
    float param_var_amount_1 = amount;
    float param_var_squircleAmount = squircleAmount;
    float param_var_power_1 = squirclePower;
    float param_var_depth = notchDepth;
    return sd_dynamic_notch(param_var_p_1, param_var_halfSize_1, param_var_radius_1, param_var_amount_1, param_var_squircleAmount, param_var_power_1, param_var_depth);
}

static inline __attribute__((always_inline))
float inherited_shape_mask_alpha(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 32768u) == 0u)
    {
        return 1.0;
    }
    uint primitive = uint(precise::max(pc.color2.x, 0.0) + 0.5);
    float4 rect = pc.effect1;
    float2 halfSize = precise::max(rect.zw * 0.5, float2(0.5));
    float2 p = pixel - (rect.xy + halfSize);
    float radius = fast::clamp(pc.color2.y, 0.0, precise::min(halfSize.x, halfSize.y));
    float sdf = 0.0;
    if (primitive == 3u)
    {
        float2 q = p / halfSize;
        sdf = (length(q) - 1.0) * precise::min(halfSize.x, halfSize.y);
    }
    else
    {
        if (primitive == 6u)
        {
            float2 param_var_p = p;
            float2 param_var_halfSize = halfSize;
            float param_var_radius = radius;
            float param_var_amount = pc.color2.z;
            float param_var_power = pc.color2.w;
            sdf = sd_squircle_box(param_var_p, param_var_halfSize, param_var_radius, param_var_amount, param_var_power);
        }
        else
        {
            if (primitive == 7u)
            {
                float4 maskParams = decode_notched_mask_params(pc);
                float2 param_var_pixel = pixel;
                float4 param_var_rect = rect;
                float param_var_cornerRadius = radius;
                float param_var_squircleAmount = maskParams.x;
                float param_var_squirclePower = maskParams.y;
                float param_var_notchAmount = maskParams.z;
                float param_var_notchDepth = maskParams.w;
                sdf = sd_notched_squircle(param_var_pixel, param_var_rect, param_var_cornerRadius, param_var_squircleAmount, param_var_squirclePower, param_var_notchAmount, param_var_notchDepth);
            }
            else
            {
                if (primitive == 1u)
                {
                    float2 param_var_p_1 = p;
                    float2 param_var_halfSize_1 = halfSize;
                    float param_var_radius_1 = 0.0;
                    sdf = sd_rounded_box(param_var_p_1, param_var_halfSize_1, param_var_radius_1);
                }
                else
                {
                    float2 param_var_p_2 = p;
                    float2 param_var_halfSize_2 = halfSize;
                    float param_var_radius_2 = radius;
                    sdf = sd_rounded_box(param_var_p_2, param_var_halfSize_2, param_var_radius_2);
                }
            }
        }
    }
    return 1.0 - smoothstep(-0.75, 0.0, sdf);
}

static inline __attribute__((always_inline))
float media_geometry_coverage(thread const SurfacePoint& surface, thread const float2& samplePoint, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (!bool(surface.inside))
    {
        return 0.0;
    }
    float2 param_var_p = pc.rect.xy + (surface.uv * pc.rect.zw);
    float2 param_var_pixel = samplePoint;
    return media_primitive_mask(param_var_p, pc) * inherited_shape_mask_alpha(param_var_pixel, pc);
}

static inline __attribute__((always_inline))
float4 sample_media_blur_vertical(thread const float2& samplePoint, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    int radius = clamp(int(rint(pc.effect0.z)), 0, 32);
    int _1940 = max(1, (radius / 6));
    float sigma = precise::max(float(radius) * 0.5, 1.0);
    uint2 _1946 = uint2(mediaBlurBuffer.get_width(), mediaBlurBuffer.get_height());
    uint2 sourceSizeDimensions;
    sourceSizeDimensions.x = _1946.x;
    sourceSizeDimensions.y = _1946.y;
    int2 sourceSize = int2(sourceSizeDimensions);
    int2 centerPixel = int2(floor(samplePoint));
    bool premultiplied = media_premultiplied_alpha(pc);
    float3 weightedRgb = float3(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;
    int _1958 = -radius;
    for (int stepSize = _1940, y = _1958; y <= radius; y += stepSize)
    {
        float weight = exp((-float(y * y)) / ((2.0 * sigma) * sigma));
        int2 sourcePixel = clamp(centerPixel + int2(0, y), int2(0), sourceSize - int2(1));
        spvImageFence(mediaBlurBuffer);
        float4 sampleColor = mediaBlurBuffer.read(uint2(uint2(sourcePixel)));
        weightedRgb += (sampleColor.xyz * weight);
        weightedAlpha += (sampleColor.w * weight);
        weightSum += weight;
    }
    float alpha = weightedAlpha / precise::max(weightSum, 9.9999997473787516355514526367188e-05);
    float3 temp_var_ternary;
    if (premultiplied)
    {
        temp_var_ternary = weightedRgb / float3(precise::max(weightSum, 9.9999997473787516355514526367188e-05));
    }
    else
    {
        float3 temp_var_ternary_1;
        if (weightedAlpha > 9.9999997473787516355514526367188e-05)
        {
            temp_var_ternary_1 = weightedRgb / float3(weightedAlpha);
        }
        else
        {
            temp_var_ternary_1 = float3(0.0);
        }
        temp_var_ternary = temp_var_ternary_1;
    }
    float3 rgb = temp_var_ternary;
    return float4(rgb, alpha);
}

static inline __attribute__((always_inline))
float4 catmull_rom_weights(thread const float& fraction)
{
    float f2 = fraction * fraction;
    float f3 = f2 * fraction;
    return float4((((-0.5) * fraction) + f2) - (0.5 * f3), (1.0 - (2.5 * f2)) + (1.5 * f3), ((0.5 * fraction) + (2.0 * f2)) - (1.5 * f3), ((-0.5) * f2) + (0.5 * f3));
}

static inline __attribute__((always_inline))
float4 sample_media_texture_cubic_level(thread const float2& uv, thread const int& lodLevel, texture2d<float> mediaTexture, sampler mediaTextureSampler)
{
    uint param_var_level = uint(lodLevel);
    float2 sourceSize = media_mip_size(param_var_level, mediaTexture);
    float2 inverseSize = float2(1.0) / precise::max(sourceSize, float2(1.0));
    float2 samplePosition = fast::clamp(uv, float2(0.0), float2(1.0)) * sourceSize;
    float2 texel1 = floor(samplePosition - float2(0.5)) + float2(0.5);
    float2 fraction = samplePosition - texel1;
    float param_var_fraction = fraction.x;
    float4 weightsX = catmull_rom_weights(param_var_fraction);
    float param_var_fraction_1 = fraction.y;
    float4 weightsY = catmull_rom_weights(param_var_fraction_1);
    float2 centreWeights = float2(precise::max(weightsX.y + weightsX.z, 9.9999997473787516355514526367188e-05), precise::max(weightsY.y + weightsY.z, 9.9999997473787516355514526367188e-05));
    float2 centreOffset = float2(weightsX.z / centreWeights.x, weightsY.z / centreWeights.y);
    float3 sampleX = float3(texel1.x - 1.0, texel1.x + centreOffset.x, texel1.x + 2.0);
    float3 sampleY = float3(texel1.y - 1.0, texel1.y + centreOffset.y, texel1.y + 2.0);
    float3 combinedX = float3(weightsX.x, centreWeights.x, weightsX.w);
    float3 combinedY = float3(weightsY.x, centreWeights.y, weightsY.w);
    float2 minimumUv = inverseSize * 0.5;
    float2 maximumUv = float2(1.0) - minimumUv;
    float4 result = float4(0.0);
    for (int y = 0; y < 3; y++)
    {
        for (int x = 0; x < 3; x++)
        {
            float2 sampleUv = fast::clamp(float2(sampleX[uint(x)], sampleY[uint(y)]) * inverseSize, minimumUv, maximumUv);
            result += ((mediaTexture.sample(mediaTextureSampler, sampleUv, level(float(lodLevel))) * combinedX[uint(x)]) * combinedY[uint(y)]);
        }
    }
    return fast::clamp(result, float4(0.0), float4(1.0));
}

static inline __attribute__((always_inline))
float4 sample_media_texture(thread const float2& uv, texture2d<float> mediaTexture, sampler mediaTextureSampler, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float lod = media_texture_lod(mediaTexture, pc);
    int lowerLod = int(floor(lod));
    int upperLod = min((lowerLod + 1), max((media_mip_levels(mediaTexture) - 1), 0));
    float2 param_var_uv = uv;
    int param_var_lodLevel = lowerLod;
    float4 lower = sample_media_texture_cubic_level(param_var_uv, param_var_lodLevel, mediaTexture, mediaTextureSampler);
    if (upperLod == lowerLod)
    {
        return lower;
    }
    float2 param_var_uv_1 = uv;
    int param_var_lodLevel_1 = upperLod;
    float4 upper = sample_media_texture_cubic_level(param_var_uv_1, param_var_lodLevel_1, mediaTexture, mediaTextureSampler);
    return mix(lower, upper, float4(fract(lod)));
}

static inline __attribute__((always_inline))
float4 sample_media(thread const float2& uv, texture2d<float> mediaTexture, sampler mediaTextureSampler, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool temp_var_logical = true;
    if (!((pc.data.y & 32u) == 0u))
    {
        temp_var_logical = pc.effect0.z <= 0.001000000047497451305389404296875;
    }
    if (temp_var_logical)
    {
        float2 param_var_uv = uv;
        return sample_media_texture(param_var_uv, mediaTexture, mediaTextureSampler, pc);
    }
    int radius = clamp(int(rint(pc.effect0.z)), 0, 32);
    if (radius <= 0)
    {
        float2 param_var_uv_1 = uv;
        return sample_media_texture(param_var_uv_1, mediaTexture, mediaTextureSampler, pc);
    }
    int stepSize = max(1, (radius / 6));
    float sigma = precise::max(float(radius) * 0.5, 1.0);
    float2 uvPerScreenPixel = abs(pc.uvRect.zw - pc.uvRect.xy) / precise::max(pc.rect.zw, float2(1.0));
    float2 uvMin = precise::min(pc.uvRect.xy, pc.uvRect.zw);
    float2 uvMax = precise::max(pc.uvRect.xy, pc.uvRect.zw);
    bool premultiplied = media_premultiplied_alpha(pc);
    float3 weightedRgb = float3(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;
    int tapCount = 0;
    int _2137 = -radius;
    spvUnsafeArray<float, 65> axisWeights;
    for (int offset = _2137; offset <= radius; offset += stepSize)
    {
        axisWeights[tapCount] = exp((-float(offset * offset)) / ((2.0 * sigma) * sigma));
        tapCount++;
    }
    float3 temp_var_ternary;
    for (int yIndex = 0; yIndex < tapCount; yIndex++)
    {
        int y = (-radius) + (yIndex * stepSize);
        for (int xIndex = 0; xIndex < tapCount; xIndex++)
        {
            int x = (-radius) + (xIndex * stepSize);
            float2 offset_1 = float2(float(x), float(y));
            float weight = axisWeights[xIndex] * axisWeights[yIndex];
            float2 sampleUv = fast::clamp(uv + (offset_1 * uvPerScreenPixel), uvMin, uvMax);
            float2 param_var_uv_2 = sampleUv;
            float4 sampleColor = sample_media_texture_linear(param_var_uv_2, mediaTexture, mediaTextureSampler, pc);
            if (premultiplied)
            {
                temp_var_ternary = sampleColor.xyz;
            }
            else
            {
                temp_var_ternary = sampleColor.xyz * sampleColor.w;
            }
            weightedRgb += (temp_var_ternary * weight);
            weightedAlpha += (sampleColor.w * weight);
            weightSum += weight;
        }
    }
    float alpha = weightedAlpha / precise::max(weightSum, 9.9999997473787516355514526367188e-05);
    float3 temp_var_ternary_1;
    if (premultiplied)
    {
        temp_var_ternary_1 = weightedRgb / float3(precise::max(weightSum, 9.9999997473787516355514526367188e-05));
    }
    else
    {
        float3 temp_var_ternary_2;
        if (weightedAlpha > 9.9999997473787516355514526367188e-05)
        {
            temp_var_ternary_2 = weightedRgb / float3(weightedAlpha);
        }
        else
        {
            temp_var_ternary_2 = float3(0.0);
        }
        temp_var_ternary_1 = temp_var_ternary_2;
    }
    float3 rgb = temp_var_ternary_1;
    return float4(rgb, alpha);
}

static inline __attribute__((always_inline))
float4 unpremultiply_media(thread float4& src, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (!media_premultiplied_alpha(pc))
    {
        return src;
    }
    float3 temp_var_ternary;
    if (src.w > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = src.xyz / float3(src.w);
    }
    else
    {
        temp_var_ternary = float3(0.0);
    }
    src = float4(temp_var_ternary.x, temp_var_ternary.y, temp_var_ternary.z, src.w);
    return src;
}

static inline __attribute__((always_inline))
float gradient_t(thread const float2& localUv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 a = pc.color2.xy;
    float2 b = pc.color2.zw;
    if ((pc.data.y & 2048u) != 0u)
    {
        float radius = precise::max(length(b - a), 9.9999997473787516355514526367188e-05);
        return fast::clamp(length(localUv - a) / radius, 0.0, 1.0);
    }
    float2 axis = b - a;
    float denom = precise::max(dot(axis, axis), 9.9999997473787516355514526367188e-05);
    return fast::clamp(dot(localUv - a, axis) / denom, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float3 media_tint_rgb(thread const float2& localUv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 1u) == 0u)
    {
        return pc.color0.xyz;
    }
    float2 param_var_localUv = localUv;
    return mix(pc.color0.xyz, pc.color1.xyz, float3(gradient_t(param_var_localUv, pc)));
}

static inline __attribute__((always_inline))
float unpack_unorm8(thread const uint& _packed, thread const uint& shift)
{
    return float((_packed >> (shift & 31u)) & 255u) / 255.0;
}

static inline __attribute__((always_inline))
float unpack_range8(thread const uint& _packed, thread const uint& shift, thread const float& minValue, thread const float& maxValue)
{
    uint param_var_packed = _packed;
    uint param_var_shift = shift;
    return mix(minValue, maxValue, unpack_unorm8(param_var_packed, param_var_shift));
}

static inline __attribute__((always_inline))
float3 apply_media_color_adjustment(thread const float3& rgb, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 8192u) == 0u)
    {
        return rgb;
    }
    uint _packed = pc.data.z;
    uint param_var_packed = _packed;
    uint param_var_shift = 0u;
    float param_var_minValue = -1.0;
    float param_var_maxValue = 1.0;
    float brightness = unpack_range8(param_var_packed, param_var_shift, param_var_minValue, param_var_maxValue);
    uint param_var_packed_1 = _packed;
    uint param_var_shift_1 = 8u;
    float param_var_minValue_1 = 0.0;
    float param_var_maxValue_1 = 4.0;
    float contrast = unpack_range8(param_var_packed_1, param_var_shift_1, param_var_minValue_1, param_var_maxValue_1);
    uint param_var_packed_2 = _packed;
    uint param_var_shift_2 = 16u;
    float param_var_minValue_2 = -4.0;
    float param_var_maxValue_2 = 4.0;
    float exposure = unpack_range8(param_var_packed_2, param_var_shift_2, param_var_minValue_2, param_var_maxValue_2);
    uint param_var_packed_3 = _packed;
    uint param_var_shift_3 = 24u;
    float invertAmount = unpack_unorm8(param_var_packed_3, param_var_shift_3);
    float3 adjusted = rgb * exp2(exposure);
    adjusted = ((adjusted - float3(0.5)) * contrast) + float3(0.5);
    adjusted += float3(brightness);
    adjusted = mix(adjusted, float3(1.0) - adjusted, float3(invertAmount));
    return fast::clamp(adjusted, float3(0.0), float3(1.0));
}

static inline __attribute__((always_inline))
float3 apply_media_auto_black_lift(thread const float3& rgb, thread const float& alpha, thread const float& backgroundFactor)
{
    if (backgroundFactor <= 0.001000000047497451305389404296875)
    {
        return rgb;
    }
    float alphaWeight = smoothstep(0.0500000007450580596923828125, 0.3499999940395355224609375, alpha);
    float strength = backgroundFactor * alphaWeight;
    if (strength <= 0.001000000047497451305389404296875)
    {
        return rgb;
    }
    float luminance = dot(rgb, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
    float blackWeight = 1.0 - smoothstep(0.0379999987781047821044921875, 0.180000007152557373046875, luminance);
    float3 raisedBlack = precise::max(rgb, float3(0.0379999987781047821044921875));
    float3 balanced = mix(rgb, raisedBlack, float3(blackWeight * 0.920000016689300537109375));
    return fast::clamp(mix(rgb, balanced, float3(strength)), float3(0.0), float3(1.0));
}

static inline __attribute__((always_inline))
float media_alpha_mask(thread const float2& localUv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 1u) == 0u)
    {
        return pc.color0.w;
    }
    float2 param_var_localUv = localUv;
    return mix(pc.color0.w, pc.color1.w, gradient_t(param_var_localUv, pc));
}

static inline __attribute__((always_inline))
float4 shade_media_surface(thread const SurfacePoint& surface, thread const float2& samplePoint, thread const float& backgroundFactor, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (!bool(surface.inside))
    {
        return float4(0.0);
    }
    float2 localUv = fast::clamp(surface.uv, float2(0.0), float2(1.0));
    float2 uv = mix(pc.uvRect.xy, pc.uvRect.zw, localUv);
    float4 temp_var_ternary;
    if ((pc.data.y & 268435456u) != 0u)
    {
        float2 param_var_samplePoint = pc.rect.xy + (localUv * pc.rect.zw);
        temp_var_ternary = sample_media_blur_vertical(param_var_samplePoint, mediaBlurBuffer, pc);
    }
    else
    {
        float2 param_var_uv = uv;
        temp_var_ternary = sample_media(param_var_uv, mediaTexture, mediaTextureSampler, pc);
    }
    float4 filtered = temp_var_ternary;
    float4 param_var_src = filtered;
    float4 _1063 = unpremultiply_media(param_var_src, pc);
    float4 src = _1063;
    float2 param_var_localUv = localUv;
    float3 tintRgb = media_tint_rgb(param_var_localUv, pc);
    if ((pc.data.y & 524288u) != 0u)
    {
        src = float4(tintRgb.x, tintRgb.y, tintRgb.z, src.w);
    }
    else
    {
        float3 _1082 = src.xyz * tintRgb;
        src = float4(_1082.x, _1082.y, _1082.z, src.w);
    }
    float3 param_var_rgb = src.xyz;
    float3 _1087 = apply_media_color_adjustment(param_var_rgb, pc);
    src = float4(_1087.x, _1087.y, _1087.z, src.w);
    float3 param_var_rgb_1 = src.xyz;
    float param_var_alpha = src.w;
    float param_var_backgroundFactor = backgroundFactor;
    float3 _1096 = apply_media_auto_black_lift(param_var_rgb_1, param_var_alpha, param_var_backgroundFactor);
    src = float4(_1096.x, _1096.y, _1096.z, src.w);
    float2 param_var_localUv_1 = localUv;
    src.w *= (media_alpha_mask(param_var_localUv_1, pc) * pc.effect0.w);
    float4 temp_var_ternary_1;
    if (src.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary_1 = src;
    }
    else
    {
        temp_var_ternary_1 = float4(0.0);
    }
    return temp_var_ternary_1;
}

static inline __attribute__((always_inline))
float4 shade_media_sample(thread const float2& samplePoint, thread const float& backgroundFactor, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_pixel = samplePoint;
    SurfacePoint surface = surface_point_for_pixel(param_var_pixel, pc);
    SurfacePoint param_var_surface = surface;
    float2 param_var_samplePoint = samplePoint;
    float coverage = media_geometry_coverage(param_var_surface, param_var_samplePoint, pc);
    if (coverage <= 0.0)
    {
        return float4(0.0);
    }
    SurfacePoint param_var_surface_1 = surface;
    float2 param_var_samplePoint_1 = samplePoint;
    float param_var_backgroundFactor = backgroundFactor;
    float4 src = shade_media_surface(param_var_surface_1, param_var_samplePoint_1, param_var_backgroundFactor, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    src.w *= coverage;
    float4 temp_var_ternary;
    if (src.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary = src;
    }
    else
    {
        temp_var_ternary = float4(0.0);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float4 resolve_transformed_media(thread const float2& pixelCenter, thread const float& backgroundFactor, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_samplePoint = pixelCenter + float2(-0.375, -0.125);
    float param_var_backgroundFactor = backgroundFactor;
    float4 s0 = shade_media_sample(param_var_samplePoint, param_var_backgroundFactor, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_1 = pixelCenter + float2(0.125, -0.375);
    float param_var_backgroundFactor_1 = backgroundFactor;
    float4 s1 = shade_media_sample(param_var_samplePoint_1, param_var_backgroundFactor_1, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_2 = pixelCenter + float2(-0.125, 0.375);
    float param_var_backgroundFactor_2 = backgroundFactor;
    float4 s2 = shade_media_sample(param_var_samplePoint_2, param_var_backgroundFactor_2, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_3 = pixelCenter + float2(0.375, 0.125);
    float param_var_backgroundFactor_3 = backgroundFactor;
    float4 s3 = shade_media_sample(param_var_samplePoint_3, param_var_backgroundFactor_3, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float3 premultiplied = (((s0.xyz * s0.w) + (s1.xyz * s1.w)) + (s2.xyz * s2.w)) + (s3.xyz * s3.w);
    float alpha = ((s0.w + s1.w) + s2.w) + s3.w;
    premultiplied *= 0.25;
    alpha *= 0.25;
    float3 temp_var_ternary;
    if (alpha > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = premultiplied / float3(alpha);
    }
    else
    {
        temp_var_ternary = float3(0.0);
    }
    float3 rgb = temp_var_ternary;
    return float4(rgb, alpha);
}

static inline __attribute__((always_inline))
void accumulate_media_sample(thread const float2& samplePoint, thread const float& weight, thread const float& backgroundFactor, thread float3& premultiplied, thread float& alpha, thread float& weightSum, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_samplePoint = samplePoint;
    float param_var_backgroundFactor = backgroundFactor;
    float4 sampleColor = shade_media_sample(param_var_samplePoint, param_var_backgroundFactor, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    premultiplied += ((sampleColor.xyz * sampleColor.w) * weight);
    alpha += (sampleColor.w * weight);
    weightSum += weight;
}

static inline __attribute__((always_inline))
float4 resolve_accumulated_media(thread float3& premultiplied, thread float& alpha, thread const float& weightSum)
{
    alpha /= precise::max(weightSum, 9.9999997473787516355514526367188e-05);
    premultiplied /= float3(precise::max(weightSum, 9.9999997473787516355514526367188e-05));
    float3 temp_var_ternary;
    if (alpha > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = premultiplied / float3(alpha);
    }
    else
    {
        temp_var_ternary = float3(0.0);
    }
    float3 rgb = temp_var_ternary;
    return float4(rgb, alpha);
}

static inline __attribute__((always_inline))
float4 resolve_filtered_media(thread const float2& pixelCenter, thread const float& backgroundFactor, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool temp_var_logical = false;
    if ((pc.data.y & 67108864u) != 0u)
    {
        temp_var_logical = (pc.data.y & 32u) != 0u;
    }
    if (temp_var_logical)
    {
        spvUnsafeArray<float2, 4> _683 = spvUnsafeArray<float2, 4>({ float2(-0.375, -0.125), float2(0.125, -0.375), float2(-0.125, 0.375), float2(0.375, 0.125) });
        spvUnsafeArray<float2, 4> offsets = _683;
        float coverage = 0.0;
        for (int index = 0; index < 4; index++)
        {
            float2 samplePoint = pixelCenter + offsets[index];
            float2 param_var_pixel = samplePoint;
            SurfacePoint surface = surface_point_for_pixel(param_var_pixel, pc);
            SurfacePoint param_var_surface = surface;
            float2 param_var_samplePoint = samplePoint;
            coverage += media_geometry_coverage(param_var_surface, param_var_samplePoint, pc);
        }
        if (coverage <= 0.0)
        {
            return float4(0.0);
        }
        float2 param_var_pixel_1 = pixelCenter;
        SurfacePoint centerSurface = surface_point_for_pixel(param_var_pixel_1, pc);
        SurfacePoint param_var_surface_1 = centerSurface;
        float2 param_var_samplePoint_1 = pixelCenter;
        float param_var_backgroundFactor = backgroundFactor;
        float4 src = shade_media_surface(param_var_surface_1, param_var_samplePoint_1, param_var_backgroundFactor, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
        if (src.w <= 0.001000000047497451305389404296875)
        {
            return float4(0.0);
        }
        src.w *= (coverage * 0.25);
        float4 temp_var_ternary;
        if (src.w > 0.001000000047497451305389404296875)
        {
            temp_var_ternary = src;
        }
        else
        {
            temp_var_ternary = float4(0.0);
        }
        return temp_var_ternary;
    }
    float3 premultiplied = float3(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float2 param_var_samplePoint_2 = pixelCenter + float2(-0.375, -0.125);
    float param_var_weight = 0.25;
    float param_var_backgroundFactor_1 = backgroundFactor;
    accumulate_media_sample(param_var_samplePoint_2, param_var_weight, param_var_backgroundFactor_1, premultiplied, alpha, weightSum, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_3 = pixelCenter + float2(0.125, -0.375);
    float param_var_weight_1 = 0.25;
    float param_var_backgroundFactor_2 = backgroundFactor;
    accumulate_media_sample(param_var_samplePoint_3, param_var_weight_1, param_var_backgroundFactor_2, premultiplied, alpha, weightSum, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_4 = pixelCenter + float2(-0.125, 0.375);
    float param_var_weight_2 = 0.25;
    float param_var_backgroundFactor_3 = backgroundFactor;
    accumulate_media_sample(param_var_samplePoint_4, param_var_weight_2, param_var_backgroundFactor_3, premultiplied, alpha, weightSum, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float2 param_var_samplePoint_5 = pixelCenter + float2(0.375, 0.125);
    float param_var_weight_3 = 0.25;
    float param_var_backgroundFactor_4 = backgroundFactor;
    accumulate_media_sample(param_var_samplePoint_5, param_var_weight_3, param_var_backgroundFactor_4, premultiplied, alpha, weightSum, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    float3 param_var_premultiplied = premultiplied;
    float param_var_alpha = alpha;
    float param_var_weightSum = weightSum;
    float4 _755 = resolve_accumulated_media(param_var_premultiplied, param_var_alpha, param_var_weightSum);
    return _755;
}

static inline __attribute__((always_inline))
float4 blend_over(thread const float4& dst, thread const float4& src)
{
    float outA = src.w + (dst.w * (1.0 - src.w));
    float3 outRgb = (src.xyz * src.w) + ((dst.xyz * dst.w) * (1.0 - src.w));
    if (outA > 9.9999997473787516355514526367188e-05)
    {
        outRgb /= float3(outA);
    }
    return float4(outRgb, outA);
}

static inline __attribute__((always_inline))
void src_main(thread const uint3& dispatchThread, thread uint3& gl_NumWorkGroups, texture2d<float, access::read_write> colorBuffer, texture2d<float> mediaTexture, sampler mediaTextureSampler, texture2d<float, access::read_write> mediaBlurBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint tail = pc.data.x >> (8u & 31u);
    uint2 exactExtent = (gl_NumWorkGroups.xy * uint2(8u)) - uint2(tail & 7u, (tail >> (3u & 31u)) & 7u);
    if (any(dispatchThread.xy >= exactExtent))
    {
        return;
    }
    int2 pixel = dispatch_origin(pc) + int2(dispatchThread.xy);
    uint2 _199 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _199.x;
    screenSizeDimensions.y = _199.y;
    int2 screenSize = int2(screenSizeDimensions);
    bool temp_var_logical = true;
    if (!(pixel.x < 0))
    {
        temp_var_logical = pixel.y < 0;
    }
    bool temp_var_logical_1 = true;
    if (!temp_var_logical)
    {
        temp_var_logical_1 = pixel.x >= screenSize.x;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = pixel.y >= screenSize.y;
    }
    if (temp_var_logical_2)
    {
        return;
    }
    float2 p = float2(pixel) + float2(0.5);
    if ((pc.data.y & 134217728u) != 0u)
    {
        float2 param_var_samplePoint = p;
        mediaBlurBuffer.write(sample_media_blur_horizontal(param_var_samplePoint, mediaTexture, mediaTextureSampler, pc), uint2(uint2(pixel)));
        return;
    }
    bool transformed = (pc.data.y & 4096u) != 0u;
    float samplePad = 1.0;
    bool temp_var_logical_3 = false;
    if (!transformed)
    {
        bool temp_var_logical_4 = true;
        if (!(p.x < (pc.rect.x - samplePad)))
        {
            temp_var_logical_4 = p.y < (pc.rect.y - samplePad);
        }
        bool temp_var_logical_5 = true;
        if (!temp_var_logical_4)
        {
            temp_var_logical_5 = p.x > ((pc.rect.x + pc.rect.z) + samplePad);
        }
        bool temp_var_logical_6 = true;
        if (!temp_var_logical_5)
        {
            temp_var_logical_6 = p.y > ((pc.rect.y + pc.rect.w) + samplePad);
        }
        temp_var_logical_3 = temp_var_logical_6;
    }
    if (temp_var_logical_3)
    {
        return;
    }
    float backgroundFactor = media_black_background_factor(pc);
    float4 temp_var_ternary;
    if (transformed)
    {
        float2 param_var_pixelCenter = p;
        float param_var_backgroundFactor = backgroundFactor;
        temp_var_ternary = resolve_transformed_media(param_var_pixelCenter, param_var_backgroundFactor, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    }
    else
    {
        float2 param_var_pixelCenter_1 = p;
        float param_var_backgroundFactor_1 = backgroundFactor;
        temp_var_ternary = resolve_filtered_media(param_var_pixelCenter_1, param_var_backgroundFactor_1, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
    }
    float4 src = temp_var_ternary;
    if (src.w <= 0.001000000047497451305389404296875)
    {
        return;
    }
    spvImageFence(colorBuffer);
    float4 dst = colorBuffer.read(uint2(uint2(pixel)));
    float4 param_var_dst = dst;
    float4 param_var_src = src;
    colorBuffer.write(blend_over(param_var_dst, param_var_src), uint2(uint2(pixel)));
}

kernel void media_2d_comp(constant type_ConstantBuffer_Renderer2DConstants& pc [[buffer(0)]], texture2d<float> mediaTexture [[texture(0)]], texture2d<float, access::read_write> mediaBlurBuffer [[texture(1)]], texture2d<float, access::read_write> colorBuffer [[texture(2)]], sampler mediaTextureSampler [[sampler(0)]], uint3 gl_NumWorkGroups [[threadgroups_per_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, gl_NumWorkGroups, colorBuffer, mediaTexture, mediaTextureSampler, mediaBlurBuffer, pc);
}
