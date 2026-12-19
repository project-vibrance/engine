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

static inline __attribute__((always_inline))
int2 dispatch_origin(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> (16u & 31u)) & 65535u));
}

static inline __attribute__((always_inline))
float shape_feather(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float temp_var_ternary;
    if ((pc.data.y & (2097152u | 4194304u)) != 0u)
    {
        temp_var_ternary = 0.0;
    }
    else
    {
        temp_var_ternary = precise::max(pc.effect1.z, 0.0);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float sd_rounded_box(thread const float2& p, thread const float2& halfSize, thread const float& radius)
{
    float2 q = abs(p) - precise::max(halfSize - float2(radius), float2(0.0));
    return (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
}

static inline __attribute__((always_inline))
float sd_liquid_union(thread const float2& pixel, thread const float4& bounds, thread const float4& first, thread const float4& second)
{
    float2 firstSize = first.zw * bounds.zw;
    float2 secondSize = second.zw * bounds.zw;
    float2 firstCentre = bounds.xy + ((first.xy + (first.zw * 0.5)) * bounds.zw);
    float2 secondCentre = bounds.xy + ((second.xy + (second.zw * 0.5)) * bounds.zw);
    float firstRadius = precise::min(firstSize.x, firstSize.y) * 0.5;
    float secondRadius = precise::min(secondSize.x, secondSize.y) * 0.5;
    float panelCorner = precise::min(secondRadius, bounds.z * 0.119999997317790985107421875);
    secondRadius = mix(secondRadius, panelCorner, smoothstep(0.37000000476837158203125, 0.89999997615814208984375, second.z));
    float2 param_var_p = pixel - firstCentre;
    float2 param_var_halfSize = firstSize * 0.5;
    float param_var_radius = firstRadius;
    float a = sd_rounded_box(param_var_p, param_var_halfSize, param_var_radius);
    float2 param_var_p_1 = pixel - secondCentre;
    float2 param_var_halfSize_1 = secondSize * 0.5;
    float param_var_radius_1 = secondRadius;
    float b = sd_rounded_box(param_var_p_1, param_var_halfSize_1, param_var_radius_1);
    if (firstRadius < 0.25)
    {
        return b;
    }
    if (secondRadius < 0.25)
    {
        return a;
    }
    float2 separation = abs(firstCentre - secondCentre) - ((firstSize + secondSize) * 0.5);
    float radius = precise::min(firstRadius, secondRadius);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.319999992847442626953125, precise::max(separation.x, separation.y));
    float reach = precise::max(0.00999999977648258209228515625, (radius * 2.0) * proximity);
    float blend = precise::max(reach - abs(a - b), 0.0) / reach;
    return precise::min(a, b) - (((reach * blend) * blend) * 0.25);
}

static inline __attribute__((always_inline))
float sd_box(thread const float2& p, thread const float2& halfSize)
{
    float2 q = abs(p) - halfSize;
    return length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0);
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
float sd_notched_squircle(thread const float2& pixel, thread const float4& rect, thread const float& cornerRadius, thread const float& squircleAmount, thread const float& squirclePower, thread const float& notchAmount, thread const float& notchDepthOverride)
{
    float2 size = precise::max(rect.zw, float2(1.0));
    float amount = fast::clamp(notchAmount, 0.0, 1.0);
    float autoDepth = fast::clamp(size.y * 0.62000000476837158203125, 0.0, 92.0);
    float temp_var_ternary;
    if (notchDepthOverride > 0.5)
    {
        temp_var_ternary = notchDepthOverride;
    }
    else
    {
        temp_var_ternary = autoDepth;
    }
    float requestedDepth = temp_var_ternary;
    if (amount <= 0.00999999977648258209228515625)
    {
        float2 halfSize = precise::max(size * 0.5, float2(0.5));
        float2 center = rect.xy + halfSize;
        float2 param_var_p = pixel - center;
        float2 param_var_halfSize = halfSize;
        float param_var_radius = fast::clamp(cornerRadius, 0.0, precise::min(halfSize.x, halfSize.y));
        float param_var_amount = squircleAmount;
        float param_var_power = squirclePower;
        return sd_squircle_box(param_var_p, param_var_halfSize, param_var_radius, param_var_amount, param_var_power);
    }
    float2 halfSize_1 = precise::max(size * 0.5, float2(0.5));
    float2 center_1 = rect.xy + halfSize_1;
    float radius = fast::clamp(cornerRadius, 0.0, precise::min(halfSize_1.x, halfSize_1.y));
    float2 param_var_p_1 = pixel - center_1;
    float2 param_var_halfSize_1 = halfSize_1;
    float param_var_radius_1 = radius;
    float param_var_amount_1 = amount;
    float param_var_squircleAmount = squircleAmount;
    float param_var_power_1 = squirclePower;
    float param_var_depth = requestedDepth;
    return sd_dynamic_notch(param_var_p_1, param_var_halfSize_1, param_var_radius_1, param_var_amount_1, param_var_squircleAmount, param_var_power_1, param_var_depth);
}

static inline __attribute__((always_inline))
float shape_sdf(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.x & 255u) == 11u)
    {
        float2 param_var_pixel = pixel;
        float4 param_var_bounds = pc.rect;
        float4 param_var_first = pc.uvRect;
        float4 param_var_second = pc.effect1;
        return sd_liquid_union(param_var_pixel, param_var_bounds, param_var_first, param_var_second);
    }
    bool temp_var_logical = false;
    if ((pc.data.y & 2097152u) != 0u)
    {
        temp_var_logical = (pc.data.y & 4194304u) == 0u;
    }
    if (temp_var_logical)
    {
        float2 halfSize = precise::max(pc.rect.zw * 0.5, float2(0.5));
        float2 center = pc.rect.xy + halfSize;
        float2 param_var_p = pixel - center;
        float2 param_var_halfSize = halfSize;
        return sd_box(param_var_p, param_var_halfSize);
    }
    float2 halfSize_1 = precise::max(pc.rect.zw * 0.5, float2(0.5));
    float2 center_1 = pc.rect.xy + halfSize_1;
    float2 p = pixel - center_1;
    if ((pc.data.x & 255u) == 3u)
    {
        float2 q = p / halfSize_1;
        return (length(q) - 1.0) * precise::min(halfSize_1.x, halfSize_1.y);
    }
    float temp_var_ternary;
    if ((pc.data.x & 255u) == 1u)
    {
        temp_var_ternary = 0.0;
    }
    else
    {
        float temp_var_ternary_1;
        if ((pc.data.y & 4194304u) != 0u)
        {
            temp_var_ternary_1 = pc.effect0.y;
        }
        else
        {
            temp_var_ternary_1 = pc.effect1.x;
        }
        temp_var_ternary = fast::clamp(temp_var_ternary_1, 0.0, precise::min(halfSize_1.x, halfSize_1.y));
    }
    float radius = temp_var_ternary;
    float squircleAmount = fast::clamp(pc.uvRect.x, 0.0, 1.0);
    float temp_var_ternary_2;
    if (pc.uvRect.y <= 0.001000000047497451305389404296875)
    {
        temp_var_ternary_2 = 4.0;
    }
    else
    {
        temp_var_ternary_2 = pc.uvRect.y;
    }
    float squirclePower = fast::clamp(temp_var_ternary_2, 2.0, 5.0);
    if ((pc.data.x & 255u) == 6u)
    {
        float2 param_var_p_1 = p;
        float2 param_var_halfSize_1 = halfSize_1;
        float param_var_radius = radius;
        float param_var_amount = squircleAmount;
        float param_var_power = squirclePower;
        return sd_squircle_box(param_var_p_1, param_var_halfSize_1, param_var_radius, param_var_amount, param_var_power);
    }
    if ((pc.data.x & 255u) == 7u)
    {
        float2 param_var_pixel_1 = pixel;
        float4 param_var_rect = pc.rect;
        float param_var_cornerRadius = radius;
        float param_var_squircleAmount = squircleAmount;
        float param_var_squirclePower = squirclePower;
        float param_var_notchAmount = pc.uvRect.z;
        float param_var_notchDepthOverride = pc.uvRect.w;
        return sd_notched_squircle(param_var_pixel_1, param_var_rect, param_var_cornerRadius, param_var_squircleAmount, param_var_squirclePower, param_var_notchAmount, param_var_notchDepthOverride);
    }
    float2 param_var_p_2 = p;
    float2 param_var_halfSize_2 = halfSize_1;
    float param_var_radius_1 = radius;
    return sd_rounded_box(param_var_p_2, param_var_halfSize_2, param_var_radius_1);
}

static inline __attribute__((always_inline))
float shape_softness(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float temp_var_ternary;
    if ((pc.data.y & 2097152u) != 0u)
    {
        temp_var_ternary = 0.75;
    }
    else
    {
        temp_var_ternary = precise::max(pc.effect1.y, 0.75);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float shape_mask(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float featherRadius = shape_feather(pc);
    if (featherRadius > 0.001000000047497451305389404296875)
    {
        float2 param_var_pixel = pixel;
        return 1.0 - smoothstep(0.0, featherRadius, shape_sdf(param_var_pixel, pc));
    }
    float softness = shape_softness(pc);
    float2 param_var_pixel_1 = pixel;
    return smoothstep(softness, -softness, shape_sdf(param_var_pixel_1, pc));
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
float inherited_shape_mask(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 2097152u) == 0u)
    {
        return 1.0;
    }
    uint primitive = uint(precise::max(pc.color2.x, 0.0) + 0.5);
    float2 halfSize = precise::max(pc.effect1.zw * 0.5, float2(0.5));
    float2 center = pc.effect1.xy + halfSize;
    float2 p = pixel - center;
    float2 param_var_p = p;
    float2 param_var_halfSize = halfSize;
    float sdf = sd_box(param_var_p, param_var_halfSize);
    if (primitive == 3u)
    {
        float2 q = p / halfSize;
        sdf = (length(q) - 1.0) * precise::min(halfSize.x, halfSize.y);
    }
    else
    {
        if (primitive == 6u)
        {
            float radius = fast::clamp(pc.color2.y, 0.0, precise::min(halfSize.x, halfSize.y));
            float2 param_var_p_1 = p;
            float2 param_var_halfSize_1 = halfSize;
            float param_var_radius = radius;
            float param_var_amount = pc.color2.z;
            float param_var_power = pc.color2.w;
            sdf = sd_squircle_box(param_var_p_1, param_var_halfSize_1, param_var_radius, param_var_amount, param_var_power);
        }
        else
        {
            if (primitive == 7u)
            {
                float radius_1 = fast::clamp(pc.color2.y, 0.0, precise::min(halfSize.x, halfSize.y));
                float4 maskParams = decode_notched_mask_params(pc);
                float2 param_var_pixel = pixel;
                float4 param_var_rect = pc.effect1;
                float param_var_cornerRadius = radius_1;
                float param_var_squircleAmount = maskParams.x;
                float param_var_squirclePower = maskParams.y;
                float param_var_notchAmount = maskParams.z;
                float param_var_notchDepthOverride = maskParams.w;
                sdf = sd_notched_squircle(param_var_pixel, param_var_rect, param_var_cornerRadius, param_var_squircleAmount, param_var_squirclePower, param_var_notchAmount, param_var_notchDepthOverride);
            }
            else
            {
                if (primitive == 2u)
                {
                    float radius_2 = fast::clamp(pc.color2.y, 0.0, precise::min(halfSize.x, halfSize.y));
                    float2 param_var_p_2 = p;
                    float2 param_var_halfSize_2 = halfSize;
                    float param_var_radius_1 = radius_2;
                    sdf = sd_rounded_box(param_var_p_2, param_var_halfSize_2, param_var_radius_1);
                }
            }
        }
    }
    if ((pc.data.y & 536870912u) != 0u)
    {
        return smoothstep(0.0, 1.0, sdf);
    }
    if ((pc.data.y & 16384u) != 0u)
    {
        float temp_var_ternary;
        if (sdf <= 0.0)
        {
            temp_var_ternary = 1.0;
        }
        else
        {
            temp_var_ternary = 0.0;
        }
        return temp_var_ternary;
    }
    return smoothstep(1.0, -1.0, sdf);
}

static inline __attribute__((always_inline))
float gradient_t(thread const float2& localUv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 temp_var_ternary;
    if ((pc.data.y & 2097152u) != 0u)
    {
        temp_var_ternary = pc.uvRect.xy;
    }
    else
    {
        temp_var_ternary = pc.color2.xy;
    }
    float2 start = temp_var_ternary;
    float2 temp_var_ternary_1;
    if ((pc.data.y & 2097152u) != 0u)
    {
        temp_var_ternary_1 = pc.uvRect.zw;
    }
    else
    {
        temp_var_ternary_1 = pc.color2.zw;
    }
    float2 end = temp_var_ternary_1;
    float2 axis = end - start;
    float len2 = dot(axis, axis);
    if (len2 <= 9.9999997473787516355514526367188e-05)
    {
        return 0.0;
    }
    if ((pc.data.y & 2048u) != 0u)
    {
        return fast::clamp(length(localUv - start) / sqrt(len2), 0.0, 1.0);
    }
    return fast::clamp(dot(localUv - start, axis) / len2, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float blur_gradient_alpha_factor(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 1u) == 0u)
    {
        return 1.0;
    }
    float2 localUv = (pixel - pc.rect.xy) / precise::max(pc.rect.zw, float2(1.0));
    float2 param_var_localUv = localUv;
    float alpha = mix(pc.color0.w, pc.color1.w, gradient_t(param_var_localUv, pc));
    if ((pc.data.y & 1048576u) != 0u)
    {
        return fast::clamp(alpha, 0.0, 1.0);
    }
    float maxAlpha = precise::max(precise::max(pc.color0.w, pc.color1.w), 9.9999997473787516355514526367188e-05);
    return fast::clamp(alpha / maxAlpha, 0.0, 1.0);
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
uint blur_pass_index(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint temp_var_ternary;
    if ((pc.data.y & 4194304u) != 0u)
    {
        temp_var_ternary = 0u;
    }
    else
    {
        temp_var_ternary = pc.data.z & 65535u;
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float2 blur_primary_axis(thread const uint& passIndex)
{
    uint mode = passIndex % 3u;
    if (mode == 1u)
    {
        return fast::normalize(float2(1.0));
    }
    if (mode == 2u)
    {
        return fast::normalize(float2(1.0, -1.0));
    }
    return float2(1.0, 0.0);
}

static inline __attribute__((always_inline))
float2 blur_axis(thread const uint& passIndex, thread const bool& perpendicular)
{
    uint param_var_passIndex = passIndex;
    float2 axis = blur_primary_axis(param_var_passIndex);
    float2 temp_var_ternary;
    if (perpendicular)
    {
        temp_var_ternary = float2(-axis.y, axis.x);
    }
    else
    {
        temp_var_ternary = axis;
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float4 source_color(thread const int2& pixel, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    spvImageFence(sceneColorBuffer);
    float4 source = sceneColorBuffer.read(uint2(uint2(pixel)));
    if ((pc.data.z & 2147483648u) != 0u)
    {
        float4 param_var_dst = uiStaticSurface.read(uint2(uint2(pixel)));
        float4 param_var_src = source;
        source = blend_over(param_var_dst, param_var_src);
    }
    if ((pc.data.z & 1073741824u) != 0u)
    {
        float4 param_var_dst_1 = uiExternalBackdropSurface.read(uint2(uint2(pixel)));
        float4 param_var_src_1 = source;
        source = blend_over(param_var_dst_1, param_var_src_1);
    }
    bool temp_var_logical = false;
    if ((pc.data.y & 4194304u) != 0u)
    {
        temp_var_logical = (pc.data.z & 536870912u) != 0u;
    }
    if (temp_var_logical)
    {
        float2 p = float2(pixel) + float2(0.5);
        bool temp_var_logical_1 = false;
        if (all(p >= pc.color0.xy))
        {
            temp_var_logical_1 = all(p <= (pc.color0.xy + pc.color0.zw));
        }
        if (temp_var_logical_1)
        {
            float y = (p.y - pc.color0.y) / precise::max(pc.color0.w, 1.0);
            float t = fast::clamp((y - pc.color1.z) / precise::max(pc.color1.w - pc.color1.z, 9.9999997473787516355514526367188e-05), 0.0, 1.0);
            float alpha = fast::clamp(mix(pc.color1.x, pc.color1.y, t), 0.0, 1.0);
            float3 capColour = float3(float((pc.data.x >> (8u & 31u)) & 255u), float((pc.data.x >> (16u & 31u)) & 255u), float((pc.data.x >> (24u & 31u)) & 255u)) / float3(255.0);
            float4 param_var_dst_2 = float4(capColour, alpha);
            float4 param_var_src_2 = source;
            source = blend_over(param_var_dst_2, param_var_src_2);
        }
    }
    return source;
}

static inline __attribute__((always_inline))
float4 blur_input_color(thread const int2& pixel, thread const bool& readScratch, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 67108864u) != 0u)
    {
        int2 start = int2(pc.rect.xy);
        int2 end = int2(pc.rect.xy + pc.rect.zw);
        bool temp_var_logical = true;
        if (!(pixel.y < start.y))
        {
            temp_var_logical = pixel.y >= end.y;
        }
        bool temp_var_logical_1 = true;
        if (!temp_var_logical)
        {
            bool temp_var_logical_2 = false;
            if (!readScratch)
            {
                bool temp_var_logical_3 = true;
                if (!(pixel.x < start.x))
                {
                    temp_var_logical_3 = pixel.x >= end.x;
                }
                temp_var_logical_2 = temp_var_logical_3;
            }
            temp_var_logical_1 = temp_var_logical_2;
        }
        if (temp_var_logical_1)
        {
            return float4(0.0);
        }
    }
    float4 temp_var_ternary;
    if (readScratch)
    {
        spvImageFence(tempSurface);
        temp_var_ternary = tempSurface.read(uint2(uint2(pixel)));
    }
    else
    {
        int2 param_var_pixel = pixel;
        temp_var_ternary = source_color(param_var_pixel, sceneColorBuffer, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float4 blur_input_color_at(thread const float2& coord, thread const bool& readScratch, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint2 _3019 = uint2(uiBlurSurface.get_width(), uiBlurSurface.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _3019.x;
    screenSizeDimensions.y = _3019.y;
    int2 screenSize = int2(screenSizeDimensions);
    float2 clamped = fast::clamp(coord, float2(0.0), float2(screenSize - int2(1)));
    if ((pc.data.y & 16777216u) != 0u)
    {
        float2 lo = fast::clamp(ceil(pc.uvRect.xy), float2(0.0), float2(screenSize - int2(1)));
        float2 hi = fast::clamp(floor(pc.uvRect.xy + pc.uvRect.zw) - float2(1.0), lo, float2(screenSize - int2(1)));
        clamped = fast::clamp(clamped, lo, hi);
    }
    int2 p0 = int2(floor(clamped));
    int2 p1 = min((p0 + int2(1)), (screenSize - int2(1)));
    float2 f = fract(clamped);
    int2 param_var_pixel = p0;
    bool param_var_readScratch = readScratch;
    float4 c00 = blur_input_color(param_var_pixel, param_var_readScratch, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    if (f.x == 0.0)
    {
        if (f.y == 0.0)
        {
            return c00;
        }
        int2 param_var_pixel_1 = int2(p0.x, p1.y);
        bool param_var_readScratch_1 = readScratch;
        return mix(c00, blur_input_color(param_var_pixel_1, param_var_readScratch_1, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, pc), float4(f.y));
    }
    int2 param_var_pixel_2 = int2(p1.x, p0.y);
    bool param_var_readScratch_2 = readScratch;
    float4 c10 = blur_input_color(param_var_pixel_2, param_var_readScratch_2, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    if (f.y == 0.0)
    {
        return mix(c00, c10, float4(f.x));
    }
    int2 param_var_pixel_3 = int2(p0.x, p1.y);
    bool param_var_readScratch_3 = readScratch;
    float4 c01 = blur_input_color(param_var_pixel_3, param_var_readScratch_3, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    int2 param_var_pixel_4 = p1;
    bool param_var_readScratch_4 = readScratch;
    float4 c11 = blur_input_color(param_var_pixel_4, param_var_readScratch_4, sceneColorBuffer, tempSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    return mix(mix(c00, c10, float4(f.x)), mix(c01, c11, float4(f.x)), float4(f.y));
}

static inline __attribute__((always_inline))
float4 sample_axis_blur_at(thread const float2& pixelCoord, thread const float2& axis, thread const float& radius, thread const bool& readScratch, thread spvUnsafeArray<float, 21>& glassBlurOffsets, thread spvUnsafeArray<float, 21>& glassBlurWeights, thread spvUnsafeArray<float, 41>& glassForegroundBlurOffsets, thread spvUnsafeArray<float, 41>& glassForegroundBlurWeights, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (radius <= 0.5)
    {
        float2 param_var_coord = pixelCoord;
        bool param_var_readScratch = readScratch;
        return blur_input_color_at(param_var_coord, param_var_readScratch, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    bool highQualityForeground = (pc.data.y & 67108864u) != 0u;
    int temp_var_ternary;
    if (highQualityForeground)
    {
        temp_var_ternary = 41;
    }
    else
    {
        temp_var_ternary = 21;
    }
    int activeSampleCount = temp_var_ternary;
    float3 weightedRgb = float3(0.0);
    float alphaSum = 0.0;
    float weightSum = 0.0;
    float temp_var_ternary_1;
    float temp_var_ternary_2;
    for (int i = 0; i < activeSampleCount; i++)
    {
        if (highQualityForeground)
        {
            temp_var_ternary_1 = glassForegroundBlurOffsets[i];
        }
        else
        {
            temp_var_ternary_1 = glassBlurOffsets[i];
        }
        float offset = temp_var_ternary_1;
        if (highQualityForeground)
        {
            temp_var_ternary_2 = glassForegroundBlurWeights[i];
        }
        else
        {
            temp_var_ternary_2 = glassBlurWeights[i];
        }
        float sampleWeight = temp_var_ternary_2;
        float2 sampleCoord = pixelCoord + ((axis * offset) * radius);
        float2 param_var_coord_1 = sampleCoord;
        bool param_var_readScratch_1 = readScratch;
        float4 sampleColor = blur_input_color_at(param_var_coord_1, param_var_readScratch_1, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        weightedRgb += ((sampleColor.xyz * sampleColor.w) * sampleWeight);
        alphaSum += (sampleColor.w * sampleWeight);
        weightSum += sampleWeight;
    }
    float temp_var_ternary_3;
    if (weightSum > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary_3 = alphaSum / weightSum;
    }
    else
    {
        temp_var_ternary_3 = 0.0;
    }
    float sourceAlpha = temp_var_ternary_3;
    float3 temp_var_ternary_4;
    if (alphaSum > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary_4 = weightedRgb / float3(alphaSum);
    }
    else
    {
        temp_var_ternary_4 = float3(0.0);
    }
    float3 sourceRgb = temp_var_ternary_4;
    return float4(sourceRgb, sourceAlpha);
}

static inline __attribute__((always_inline))
float4 sample_axis_blur(thread const int2& pixel, thread const float2& axis, thread const float& radius, thread const bool& readScratch, thread spvUnsafeArray<float, 21>& glassBlurOffsets, thread spvUnsafeArray<float, 21>& glassBlurWeights, thread spvUnsafeArray<float, 41>& glassForegroundBlurOffsets, thread spvUnsafeArray<float, 41>& glassForegroundBlurWeights, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_pixelCoord = float2(pixel);
    float2 param_var_axis = axis;
    float param_var_radius = radius;
    bool param_var_readScratch = readScratch;
    return sample_axis_blur_at(param_var_pixelCoord, param_var_axis, param_var_radius, param_var_readScratch, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
}

static inline __attribute__((always_inline))
float primitive_bounds_padding(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.x & 255u) != 7u)
    {
        return 0.0;
    }
    float2 param_var_size = precise::max(pc.rect.zw, float2(1.0));
    float param_var_amount = pc.uvRect.z;
    float param_var_depth = pc.uvRect.w;
    return notch_flare_size(param_var_size, param_var_amount, param_var_depth) + 6.0;
}

static inline __attribute__((always_inline))
float glass_clamp(thread const float& value, thread const float& low, thread const float& high)
{
    return precise::min(precise::max(value, low), high);
}

static inline __attribute__((always_inline))
float glass_body_blend(thread const float& width, thread const float& height)
{
    float param_var_value = (precise::min(width, height) - 48.0) / 92.0;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float t = glass_clamp(param_var_value, param_var_low, param_var_high);
    return (t * t) * (3.0 - (2.0 * t));
}

static inline __attribute__((always_inline))
float glass_optical_diameter(thread const float& width, thread const float& height, thread const float& radius)
{
    float shortSide = precise::min(width, height);
    float temp_var_ternary;
    if (radius < 0.0)
    {
        temp_var_ternary = shortSide;
    }
    else
    {
        temp_var_ternary = 2.0 * radius;
    }
    float diameter = temp_var_ternary;
    float param_var_value = diameter;
    float param_var_low = shortSide * 0.20000000298023223876953125;
    float param_var_high = shortSide;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_edge_thickness(thread const float& width, thread const float& height, thread const float& radius)
{
    float param_var_width = width;
    float param_var_height = height;
    float body = glass_body_blend(param_var_width, param_var_height);
    float shortSide = precise::min(width, height);
    float param_var_width_1 = width;
    float param_var_height_1 = height;
    float param_var_radius = radius;
    float diameter = glass_optical_diameter(param_var_width_1, param_var_height_1, param_var_radius);
    float opticalSize = shortSide + ((diameter - shortSide) * body);
    return precise::max(opticalSize * (0.2199999988079071044921875 - (0.100000001490116119384765625 * body)), 3.0);
}

static inline __attribute__((always_inline))
float glass_rim_width(thread const float& shortSide)
{
    float param_var_value = 0.7599999904632568359375 + (shortSide * 0.01200000010430812835693359375);
    float param_var_low = 0.89999997615814208984375;
    float param_var_high = 1.89999997615814208984375;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_lens_band(thread const float& _distance, thread const float& edge, thread const float& width, thread const float& height, thread const float& normalX)
{
    float param_var_width = width;
    float param_var_height = height;
    float bevelWidth = edge * (1.0 + (((3.0 * glass_body_blend(param_var_width, param_var_height)) * normalX) * normalX));
    float param_var_value = 1.0 + (_distance / precise::max(bevelWidth, 1.0));
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_refraction_strength(thread const float& width, thread const float& height, thread float& amount, thread const float& radius)
{
    float param_var_value = amount;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    amount = glass_clamp(param_var_value, param_var_low, param_var_high);
    float shortSide = precise::min(width, height);
    float param_var_value_1 = width / 500.0;
    float param_var_low_1 = 0.3499999940395355224609375;
    float param_var_high_1 = 2.0;
    float size = glass_clamp(param_var_value_1, param_var_low_1, param_var_high_1);
    float thin = precise::min((amount * 56.0) * size, shortSide * 0.4000000059604644775390625);
    float remaining = 1.0 - amount;
    float param_var_width = width;
    float param_var_height = height;
    float param_var_radius = radius;
    float body = (glass_optical_diameter(param_var_width, param_var_height, param_var_radius) * 0.4000000059604644775390625) * (1.0 - ((remaining * remaining) * remaining));
    float param_var_width_1 = width;
    float param_var_height_1 = height;
    return thin + ((body - thin) * glass_body_blend(param_var_width_1, param_var_height_1));
}

static inline __attribute__((always_inline))
void glass_lens_offset(thread const float& _distance, thread const float& edge, thread const float& strength, thread const float& normalX, thread const float& normalY, thread const float& localX, thread const float& localY, thread const float& width, thread const float& height, thread float& offsetX, thread float& offsetY)
{
    float param_var_distance = _distance;
    float param_var_edge = edge;
    float param_var_width = width;
    float param_var_height = height;
    float param_var_normalX = normalX;
    float band = glass_lens_band(param_var_distance, param_var_edge, param_var_width, param_var_height, param_var_normalX);
    offsetY = 0.0;
    offsetX = 0.0;
    bool temp_var_logical = true;
    if (!(band <= 0.0))
    {
        temp_var_logical = strength <= 0.0;
    }
    if (temp_var_logical)
    {
        return;
    }
    float curve = (band * sqrt(band)) / (1.0 + (0.800000011920928955078125 * sqrt(precise::max(1.0 - band, 9.9999997473787516355514526367188e-05))));
    float thinX = (-normalX) * curve;
    float thinY = (-normalY) * curve;
    float param_var_width_1 = width;
    float param_var_height_1 = height;
    float body = glass_body_blend(param_var_width_1, param_var_height_1);
    if (body <= 0.0)
    {
        offsetX = thinX * strength;
        offsetY = thinY * strength;
        return;
    }
    float param_var_value = ((localX * 2.0) / precise::max(width, 1.0)) - 1.0;
    float param_var_low = -1.0;
    float param_var_high = 1.0;
    float u = glass_clamp(param_var_value, param_var_low, param_var_high);
    float param_var_value_1 = ((localY * 2.0) / precise::max(height, 1.0)) - 1.0;
    float param_var_low_1 = -1.0;
    float param_var_high_1 = 1.0;
    float v = glass_clamp(param_var_value_1, param_var_low_1, param_var_high_1);
    float shoulder = band * (2.0 - band);
    float bevel = band;
    float nx = (normalX * bevel) + ((u * 0.23999999463558197021484375) * shoulder);
    float ny = (normalY * bevel) + ((v * 0.23999999463558197021484375) * shoulder);
    float nz = sqrt(precise::max(1.0 - (bevel * bevel), 9.9999997473787516355514526367188e-05));
    float inverseNormal = 1.0 / sqrt(((nx * nx) + (ny * ny)) + (nz * nz));
    nx *= inverseNormal;
    ny *= inverseNormal;
    nz *= inverseNormal;
    float index = 1.4500000476837158203125;
    float eta = 1.0 / index;
    float transmission = (eta * nz) - sqrt(precise::max(1.0 - ((eta * eta) * (1.0 - (nz * nz))), 9.9999997473787516355514526367188e-05));
    float rayX = (transmission * nx) * index;
    float rayY = (transmission * ny) * index;
    float rayLength = sqrt((rayX * rayX) + (rayY * rayY));
    float exitCosine = sqrt(precise::max(1.0 - (rayLength * rayLength), 0.01439999975264072418212890625));
    float projection = rayLength / exitCosine;
    float foldCurve = (band * band) / (0.20000000298023223876953125 + (0.800000011920928955078125 * band));
    float travel = foldCurve * (0.85000002384185791015625 + (0.1500000059604644775390625 * precise::min((1.07000005245208740234375 * projection) / (0.550000011920928955078125 + projection), 1.0)));
    float thickness = (1.0 - ((0.14000000059604644775390625 * u) * u)) - ((0.039999999105930328369140625 * v) * v);
    float rayScale = (travel * thickness) / precise::max(rayLength, 9.9999997473787516355514526367188e-05);
    offsetX = (thinX + (((rayX * rayScale) - thinX) * body)) * strength;
    offsetY = (thinY + (((rayY * rayScale) - thinY) * body)) * strength;
}

static inline __attribute__((always_inline))
float glass_lens_footprint(thread const float& _distance, thread const float& edge, thread const float& strength, thread const float& normalX, thread const float& normalY, thread const float& localX, thread const float& localY, thread const float& width, thread const float& height)
{
    float param_var_distance = _distance + 0.5;
    float param_var_edge = edge;
    float param_var_strength = strength;
    float param_var_normalX = normalX;
    float param_var_normalY = normalY;
    float param_var_localX = localX + (normalX * 0.5);
    float param_var_localY = localY + (normalY * 0.5);
    float param_var_width = width;
    float param_var_height = height;
    float forwardX;
    float forwardY;
    glass_lens_offset(param_var_distance, param_var_edge, param_var_strength, param_var_normalX, param_var_normalY, param_var_localX, param_var_localY, param_var_width, param_var_height, forwardX, forwardY);
    float param_var_distance_1 = _distance - 0.5;
    float param_var_edge_1 = edge;
    float param_var_strength_1 = strength;
    float param_var_normalX_1 = normalX;
    float param_var_normalY_1 = normalY;
    float param_var_localX_1 = localX - (normalX * 0.5);
    float param_var_localY_1 = localY - (normalY * 0.5);
    float param_var_width_1 = width;
    float param_var_height_1 = height;
    float backwardX;
    float backwardY;
    glass_lens_offset(param_var_distance_1, param_var_edge_1, param_var_strength_1, param_var_normalX_1, param_var_normalY_1, param_var_localX_1, param_var_localY_1, param_var_width_1, param_var_height_1, backwardX, backwardY);
    float dx = (normalX + forwardX) - backwardX;
    float dy = (normalY + forwardY) - backwardY;
    float param_var_value = sqrt((dx * dx) + (dy * dy));
    float param_var_low = 1.0;
    float param_var_high = 4.0;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_rim_diffusion(thread const float& blurRadius, thread const float& band)
{
    float param_var_value = (blurRadius - 0.5) / 17.5;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float spread = glass_clamp(param_var_value, param_var_low, param_var_high);
    return ((spread * spread) * (3.0 - (2.0 * spread))) * (1.0 - ((0.819999992847442626953125 * band) * band));
}

static inline __attribute__((always_inline))
float4 liquid_backdrop(thread const float2& samplePoint, thread const float& radius, thread const float& diffusion, thread const bool& painted, thread const bool& preserveColour, thread const float2& normal, thread const float& footprint, thread spvUnsafeArray<float, 21>& glassBlurOffsets, thread spvUnsafeArray<float, 21>& glassBlurWeights, thread spvUnsafeArray<float, 41>& glassForegroundBlurOffsets, thread spvUnsafeArray<float, 41>& glassForegroundBlurWeights, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool temp_var_logical = false;
    if (!painted)
    {
        temp_var_logical = diffusion <= 0.0;
    }
    if (temp_var_logical)
    {
        float2 param_var_coord = samplePoint;
        bool param_var_readScratch = false;
        return blur_input_color_at(param_var_coord, param_var_readScratch, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    float2 param_var_pixelCoord = samplePoint;
    float2 param_var_axis = float2(0.0, 1.0);
    float param_var_radius = radius;
    bool param_var_readScratch_1 = true;
    float4 wide = sample_axis_blur_at(param_var_pixelCoord, param_var_axis, param_var_radius, param_var_readScratch_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    bool temp_var_logical_1 = true;
    if (!painted)
    {
        temp_var_logical_1 = diffusion >= 0.999000012874603271484375;
    }
    if (temp_var_logical_1)
    {
        return wide;
    }
    float2 temp_var_ternary;
    if (length(normal) > 0.100000001490116119384765625)
    {
        temp_var_ternary = normal;
    }
    else
    {
        temp_var_ternary = float2(0.0, 1.0);
    }
    float2 n = temp_var_ternary;
    float2 across = n * (0.5 * footprint);
    float2 along = float2(-n.y, n.x) * 0.5;
    float2 param_var_coord_1 = (samplePoint + across) + along;
    bool param_var_readScratch_2 = false;
    float2 param_var_coord_2 = (samplePoint + across) - along;
    bool param_var_readScratch_3 = false;
    float2 param_var_coord_3 = (samplePoint - across) + along;
    bool param_var_readScratch_4 = false;
    float2 param_var_coord_4 = (samplePoint - across) - along;
    bool param_var_readScratch_5 = false;
    float4 detail = (((blur_input_color_at(param_var_coord_1, param_var_readScratch_2, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc) + blur_input_color_at(param_var_coord_2, param_var_readScratch_3, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc)) + blur_input_color_at(param_var_coord_3, param_var_readScratch_4, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc)) + blur_input_color_at(param_var_coord_4, param_var_readScratch_5, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc)) * 0.25;
    if (!preserveColour)
    {
        float3 _3261 = mix(detail.xyz, precise::min(detail.xyz, wide.xyz), float3(mix(0.1599999964237213134765625, 0.699999988079071044921875, diffusion)));
        detail = float4(_3261.x, _3261.y, _3261.z, detail.w);
    }
    return mix(detail, wide, float4(diffusion));
}

static inline __attribute__((always_inline))
float glass_dispersion_strength(thread const float& amount)
{
    float param_var_value = amount;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    return glass_clamp(param_var_value, param_var_low, param_var_high) * 0.64999997615814208984375;
}

static inline __attribute__((always_inline))
float3 liquid_tone(thread const float3& colour)
{
    float luminance = dot(colour, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
    float bounded = fast::clamp(luminance, 0.0, 1.0);
    float mapped = (0.125 + (bounded * (0.9900000095367431640625 - (0.38999998569488525390625 * bounded)))) + (precise::max(luminance - 1.0, 0.0) * 0.20999999344348907470703125);
    if (mapped < luminance)
    {
        return colour * (mapped / precise::max(luminance, 9.9999997473787516355514526367188e-05));
    }
    return colour + (precise::max(float3(1.0) - colour, float3(0.0)) * ((mapped - luminance) / precise::max(1.0 - luminance, 9.9999997473787516355514526367188e-05)));
}

static inline __attribute__((always_inline))
void glass_rim_response(thread const float& _distance, thread const float& width, thread const float& normalX, thread const float& normalY, thread const float& strength, thread const float& light, thread const bool& painted, thread float& highlight, thread float& shade)
{
    float depth = (-_distance) / width;
    float facing = (-normalY) - (0.119999997317790985107421875 * normalX);
    float param_var_value = facing;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float key = glass_clamp(param_var_value, param_var_low, param_var_high);
    float param_var_value_1 = -facing;
    float param_var_low_1 = 0.0;
    float param_var_high_1 = 1.0;
    float counter = glass_clamp(param_var_value_1, param_var_low_1, param_var_high_1);
    float focus = (key * key) + ((0.87999999523162841796875 * counter) * counter);
    float direction = focus * (0.7200000286102294921875 + ((0.2800000011920928955078125 * focus) * focus));
    float temp_var_ternary;
    if (painted)
    {
        temp_var_ternary = 0.949999988079071044921875;
    }
    else
    {
        temp_var_ternary = 0.319999992847442626953125;
    }
    float coreDistance = depth - temp_var_ternary;
    float temp_var_ternary_1;
    if (painted)
    {
        temp_var_ternary_1 = 0.689999997615814208984375;
    }
    else
    {
        temp_var_ternary_1 = 0.550000011920928955078125;
    }
    float core = exp(((-coreDistance) * coreDistance) / temp_var_ternary_1);
    float shoulder = depth - 1.64999997615814208984375;
    float soft = exp(((-shoulder) * shoulder) / 2.650000095367431640625);
    float edgeDistance = depth - 0.20000000298023223876953125;
    float contour = exp(((-edgeDistance) * edgeDistance) / 0.5099999904632568359375);
    float side = normalX * normalX;
    float temp_var_ternary_2;
    if (painted)
    {
        temp_var_ternary_2 = ((0.550000011920928955078125 * direction) * core) + ((0.026000000536441802978515625 + (0.090999998152256011962890625 * direction)) * soft);
    }
    else
    {
        temp_var_ternary_2 = ((0.185000002384185791015625 * core) + (0.02300000004470348358154296875 * soft)) * direction;
    }
    highlight = (strength * light) * temp_var_ternary_2;
    float temp_var_ternary_3;
    if (painted)
    {
        temp_var_ternary_3 = ((0.2700000107288360595703125 + (0.12999999523162841796875 * side)) * contour) + ((0.064999997615814208984375 * side) * soft);
    }
    else
    {
        temp_var_ternary_3 = ((0.319999992847442626953125 * side) * side) * contour;
    }
    shade = strength * temp_var_ternary_3;
}

static inline __attribute__((always_inline))
void src_main(thread const uint3& dispatchThread, thread uint3& gl_NumWorkGroups, thread spvUnsafeArray<float, 21>& glassBlurOffsets, thread spvUnsafeArray<float, 21>& glassBlurWeights, thread spvUnsafeArray<float, 41>& glassForegroundBlurOffsets, thread spvUnsafeArray<float, 41>& glassForegroundBlurWeights, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint tail = pc.data.y >> (1u & 31u);
    uint2 exactExtent = (gl_NumWorkGroups.xy * uint2(8u)) - uint2(tail & 7u, (tail >> (3u & 31u)) & 7u);
    if (any(dispatchThread.xy >= exactExtent))
    {
        return;
    }
    int2 pixel = dispatch_origin(pc) + int2(dispatchThread.xy);
    uint2 _547 = uint2(uiBlurSurface.get_width(), uiBlurSurface.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _547.x;
    screenSizeDimensions.y = _547.y;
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
    if ((pc.data.y & 128u) != 0u)
    {
        uiBlurSurface.write(float4(0.0), uint2(uint2(pixel)));
        return;
    }
    if ((pc.data.y & 512u) != 0u)
    {
        bool temp_var_logical_3 = false;
        if ((pc.data.y & 16777216u) != 0u)
        {
            bool temp_var_logical_4 = true;
            if (!(pixel.x < int(ceil(pc.uvRect.x))))
            {
                temp_var_logical_4 = pixel.x >= int(floor(pc.uvRect.x + pc.uvRect.z));
            }
            temp_var_logical_3 = temp_var_logical_4;
        }
        if (temp_var_logical_3)
        {
            return;
        }
        spvImageFence(uiBlurSurface);
        float4 src = uiBlurSurface.read(uint2(uint2(pixel)));
        if (pc.effect0.z > 0.5)
        {
            float2 p = float2(pixel) + float2(0.5);
            float2 param_var_pixel = p;
            float2 param_var_pixel_1 = p;
            float2 param_var_pixel_2 = p;
            float coverage = fast::clamp(((shape_mask(param_var_pixel, pc) * inherited_shape_mask(param_var_pixel_1, pc)) * pc.effect0.w) * blur_gradient_alpha_factor(param_var_pixel_2, pc), 0.0, 1.0);
            if (coverage <= 0.001000000047497451305389404296875)
            {
                return;
            }
            spvImageFence(sceneColorBuffer);
            float4 dst = sceneColorBuffer.read(uint2(uint2(pixel)));
            if ((pc.data.y & 33554432u) != 0u)
            {
                sceneColorBuffer.write(float4(mix(dst.xyz, src.xyz, float3(coverage)), dst.w), uint2(uint2(pixel)));
                return;
            }
            bool temp_var_logical_5 = false;
            if ((pc.data.z & 2147483648u) != 0u)
            {
                temp_var_logical_5 = (pc.data.y & (4194304u | 524288u)) == (4194304u | 524288u);
            }
            if (temp_var_logical_5)
            {
                float4 cached = uiStaticSurface.read(uint2(uint2(pixel)));
                float4 param_var_dst = cached;
                float4 param_var_src = dst;
                float4 combined = blend_over(param_var_dst, param_var_src);
                float combinedAlpha = mix(combined.w, src.w, coverage);
                float temp_var_ternary;
                if (cached.w < 1.0)
                {
                    temp_var_ternary = fast::clamp((combinedAlpha - cached.w) / (1.0 - cached.w), 0.0, 1.0);
                }
                else
                {
                    temp_var_ternary = mix(dst.w, 1.0, coverage);
                }
                float alpha = temp_var_ternary;
                float3 premultiplied = mix(combined.xyz * combined.w, src.xyz * src.w, float3(coverage)) - ((cached.xyz * cached.w) * (1.0 - alpha));
                float3 temp_var_ternary_1;
                if (alpha > 9.9999997473787516355514526367188e-05)
                {
                    temp_var_ternary_1 = fast::clamp(premultiplied / float3(alpha), float3(0.0), float3(1.0));
                }
                else
                {
                    temp_var_ternary_1 = float3(0.0);
                }
                float3 colour = temp_var_ternary_1;
                sceneColorBuffer.write(float4(colour, alpha), uint2(uint2(pixel)));
                return;
            }
            float alpha_1 = mix(dst.w, src.w, coverage);
            float3 premultiplied_1 = mix(dst.xyz * dst.w, src.xyz * src.w, float3(coverage));
            float3 temp_var_ternary_2;
            if (alpha_1 > 9.9999997473787516355514526367188e-05)
            {
                temp_var_ternary_2 = premultiplied_1 / float3(alpha_1);
            }
            else
            {
                temp_var_ternary_2 = float3(0.0);
            }
            sceneColorBuffer.write(float4(temp_var_ternary_2, alpha_1), uint2(uint2(pixel)));
            return;
        }
        if (src.w <= 0.001000000047497451305389404296875)
        {
            return;
        }
        spvImageFence(sceneColorBuffer);
        float4 dst_1 = sceneColorBuffer.read(uint2(uint2(pixel)));
        float4 param_var_dst_1 = dst_1;
        float4 param_var_src_1 = src;
        sceneColorBuffer.write(blend_over(param_var_dst_1, param_var_src_1), uint2(uint2(pixel)));
        return;
    }
    float radius = fast::clamp(pc.effect0.x, 0.0, 48.0);
    float diffusionRadius = radius;
    bool liquidMaterial = (pc.data.y & 4194304u) != 0u;
    bool paintedMaterial = (pc.data.y & 524288u) != 0u;
    bool temp_var_logical_6 = false;
    if (liquidMaterial)
    {
        temp_var_logical_6 = !paintedMaterial;
    }
    bool temp_var_logical_7 = false;
    if (temp_var_logical_6)
    {
        temp_var_logical_7 = diffusionRadius > 0.5;
    }
    if (temp_var_logical_7)
    {
        radius = precise::max(radius, precise::min(precise::min(pc.rect.z, pc.rect.w) * 0.5, 28.5));
    }
    uint passIndex = blur_pass_index(pc);
    if ((pc.data.y & 131072u) != 0u)
    {
        int2 param_var_pixel_3 = pixel;
        uint param_var_passIndex = passIndex;
        bool param_var_perpendicular = false;
        float2 param_var_axis = blur_axis(param_var_passIndex, param_var_perpendicular);
        float param_var_radius = radius;
        bool param_var_readScratch = false;
        float4 blurred = sample_axis_blur(param_var_pixel_3, param_var_axis, param_var_radius, param_var_readScratch, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        tempSurface.write(blurred, uint2(uint2(pixel)));
        return;
    }
    if ((pc.data.y & 262144u) == 0u)
    {
        return;
    }
    if ((pc.data.y & 67108864u) != 0u)
    {
        int2 param_var_pixel_4 = pixel;
        uint param_var_passIndex_1 = passIndex;
        bool param_var_perpendicular_1 = true;
        float2 param_var_axis_1 = blur_axis(param_var_passIndex_1, param_var_perpendicular_1);
        float param_var_radius_1 = radius;
        bool param_var_readScratch_1 = true;
        float4 blurred_1 = sample_axis_blur(param_var_pixel_4, param_var_axis_1, param_var_radius_1, param_var_readScratch_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        float y = float(pixel.y) + 0.5;
        if (pc.color2.z > 0.0)
        {
            blurred_1.w *= smoothstep(0.0, pc.color2.z, y - pc.color2.x);
        }
        if (pc.color2.w > 0.0)
        {
            blurred_1.w *= smoothstep(0.0, pc.color2.w, pc.color2.y - y);
        }
        uiBlurSurface.write(float4(blurred_1.xyz, fast::clamp(blurred_1.w * pc.effect0.w, 0.0, 1.0)), uint2(uint2(pixel)));
        return;
    }
    float2 p_1 = float2(pixel) + float2(0.5);
    float boundsPad = precise::max(shape_feather(pc), shape_softness(pc)) + primitive_bounds_padding(pc);
    bool temp_var_logical_8 = true;
    if (!(p_1.x < (pc.rect.x - boundsPad)))
    {
        temp_var_logical_8 = p_1.y < (pc.rect.y - boundsPad);
    }
    bool temp_var_logical_9 = true;
    if (!temp_var_logical_8)
    {
        temp_var_logical_9 = p_1.x > ((pc.rect.x + pc.rect.z) + boundsPad);
    }
    bool temp_var_logical_10 = true;
    if (!temp_var_logical_9)
    {
        temp_var_logical_10 = p_1.y > ((pc.rect.y + pc.rect.w) + boundsPad);
    }
    if (temp_var_logical_10)
    {
        return;
    }
    float2 param_var_pixel_5 = p_1;
    float mask = shape_mask(param_var_pixel_5, pc);
    float2 param_var_pixel_6 = p_1;
    mask *= inherited_shape_mask(param_var_pixel_6, pc);
    if (mask <= 0.001000000047497451305389404296875)
    {
        return;
    }
    float4 source;
    if ((pc.data.y & 4194304u) != 0u)
    {
        float2 param_var_pixel_7 = p_1;
        float _distance = shape_sdf(param_var_pixel_7, pc);
        float shortSide = precise::min(pc.rect.z, pc.rect.w);
        bool paintedGlass = (pc.data.y & 524288u) != 0u;
        bool preserveColour = (pc.data.y & 268435456u) != 0u;
        bool compactLens = (pc.data.y & 134217728u) != 0u;
        bool temp_var_logical_11 = false;
        if (compactLens)
        {
            temp_var_logical_11 = (pc.data.y & 1024u) != 0u;
        }
        bool sliderLens = temp_var_logical_11;
        float temp_var_ternary_3;
        if (compactLens)
        {
            temp_var_ternary_3 = float((pc.data.z >> (21u & 31u)) & 255u) / 255.0;
        }
        else
        {
            temp_var_ternary_3 = 1.0;
        }
        float lensPresence = temp_var_ternary_3;
        float temp_var_ternary_4;
        if (compactLens)
        {
            temp_var_ternary_4 = precise::max(shortSide * 0.4199999868869781494140625, 1.0);
        }
        else
        {
            float param_var_width = pc.rect.z;
            float param_var_height = pc.rect.w;
            float param_var_radius_2 = pc.effect0.y;
            temp_var_ternary_4 = glass_edge_thickness(param_var_width, param_var_height, param_var_radius_2);
        }
        float edge = temp_var_ternary_4;
        float param_var_shortSide = shortSide;
        float rimWidth = glass_rim_width(param_var_shortSide);
        float2 normal = float2(0.0);
        float param_var_distance = _distance;
        float param_var_edge = edge;
        float param_var_width_1 = pc.rect.z;
        float param_var_height_1 = pc.rect.w;
        float param_var_normalX = 1.0;
        bool temp_var_logical_12 = true;
        if (!(glass_lens_band(param_var_distance, param_var_edge, param_var_width_1, param_var_height_1, param_var_normalX) > 0.0))
        {
            temp_var_logical_12 = _distance > ((-5.0) * rimWidth);
        }
        if (temp_var_logical_12)
        {
            float2 param_var_pixel_8 = p_1 + float2(0.5, 0.0);
            float2 param_var_pixel_9 = p_1 - float2(0.5, 0.0);
            float2 param_var_pixel_10 = p_1 + float2(0.0, 0.5);
            float2 param_var_pixel_11 = p_1 - float2(0.0, 0.5);
            normal = float2(shape_sdf(param_var_pixel_8, pc) - shape_sdf(param_var_pixel_9, pc), shape_sdf(param_var_pixel_10, pc) - shape_sdf(param_var_pixel_11, pc));
            normal /= float2(precise::max(length(normal), 9.9999997473787516355514526367188e-05));
        }
        float param_var_distance_1 = _distance;
        float param_var_edge_1 = edge;
        float param_var_width_2 = pc.rect.z;
        float param_var_height_2 = pc.rect.w;
        float param_var_normalX_1 = normal.x;
        float band = glass_lens_band(param_var_distance_1, param_var_edge_1, param_var_width_2, param_var_height_2, param_var_normalX_1);
        float temp_var_ternary_5;
        if (compactLens)
        {
            temp_var_ternary_5 = smoothstep(0.0, precise::max(shortSide * 0.119999997317790985107421875, 1.5), -_distance);
        }
        else
        {
            temp_var_ternary_5 = 1.0;
        }
        float rimTaper = temp_var_ternary_5;
        float strength = float(pc.data.z & 127u) / 127.0;
        float param_var_width_3 = pc.rect.z;
        float param_var_height_3 = pc.rect.w;
        float param_var_amount = strength;
        float param_var_radius_3 = pc.effect0.y;
        float _1215 = glass_refraction_strength(param_var_width_3, param_var_height_3, param_var_amount, param_var_radius_3);
        float bend = _1215;
        if (paintedGlass)
        {
            bend *= 0.1500000059604644775390625;
        }
        float2 local = p_1 - pc.rect.xy;
        float2 lensOffset;
        if (compactLens)
        {
            float2 fromCentre = local - (pc.rect.zw * 0.5);
            float axial = (abs(fromCentre.x) * 2.0) / precise::max(pc.rect.z, 1.0);
            float temp_var_ternary_6;
            if (sliderLens)
            {
                temp_var_ternary_6 = smoothstep(0.300000011920928955078125, 0.85000002384185791015625, axial);
            }
            else
            {
                temp_var_ternary_6 = 0.0;
            }
            float ends = temp_var_ternary_6;
            float temp_var_ternary_7;
            if (sliderLens)
            {
                temp_var_ternary_7 = mix(0.959999978542327880859375, -0.519999980926513671875, ends);
            }
            else
            {
                temp_var_ternary_7 = 0.579999983310699462890625;
            }
            float crossSection = temp_var_ternary_7;
            float2 reduction = (fromCentre * float2(0.07999999821186065673828125, crossSection)) * fast::clamp(strength * 5.0, 0.0, 1.0);
            float temp_var_ternary_8;
            if (sliderLens)
            {
                temp_var_ternary_8 = mix(abs(normal.x), 1.0, ends);
            }
            else
            {
                temp_var_ternary_8 = abs(normal.x);
            }
            float2 bevel = normal * float2(1.0, temp_var_ternary_8);
            float temp_var_ternary_9;
            if (sliderLens)
            {
                temp_var_ternary_9 = 1.7999999523162841796875;
            }
            else
            {
                temp_var_ternary_9 = 1.2999999523162841796875;
            }
            float bevelDepth = precise::min(bend * temp_var_ternary_9, edge * 0.3400000035762786865234375);
            lensOffset = (reduction - (bevel * (((bevelDepth * band) * band) * mix(0.25, 1.0, rimTaper)))) * lensPresence;
        }
        else
        {
            float param_var_distance_2 = _distance;
            float param_var_edge_2 = edge;
            float param_var_strength = bend;
            float param_var_normalX_2 = normal.x;
            float param_var_normalY = normal.y;
            float param_var_localX = local.x;
            float param_var_localY = local.y;
            float param_var_width_4 = pc.rect.z;
            float param_var_height_4 = pc.rect.w;
            float offsetX;
            float offsetY;
            glass_lens_offset(param_var_distance_2, param_var_edge_2, param_var_strength, param_var_normalX_2, param_var_normalY, param_var_localX, param_var_localY, param_var_width_4, param_var_height_4, offsetX, offsetY);
            lensOffset = float2(offsetX, offsetY);
        }
        float2 samplePoint = float2(pixel) + lensOffset;
        bool temp_var_logical_13 = false;
        if (!compactLens)
        {
            temp_var_logical_13 = dot(lensOffset, lensOffset) > 9.9999997473787516355514526367188e-05;
        }
        float2 temp_var_ternary_10;
        if (temp_var_logical_13)
        {
            temp_var_ternary_10 = -fast::normalize(lensOffset);
        }
        else
        {
            temp_var_ternary_10 = normal;
        }
        float2 opticalNormal = temp_var_ternary_10;
        bool temp_var_logical_14 = false;
        if (diffusionRadius > 0.0)
        {
            temp_var_logical_14 = band > 0.0;
        }
        float temp_var_ternary_11;
        if (temp_var_logical_14)
        {
            float param_var_distance_3 = _distance;
            float param_var_edge_3 = edge;
            float param_var_strength_1 = bend;
            float param_var_normalX_3 = normal.x;
            float param_var_normalY_1 = normal.y;
            float param_var_localX_1 = local.x;
            float param_var_localY_1 = local.y;
            float param_var_width_5 = pc.rect.z;
            float param_var_height_5 = pc.rect.w;
            temp_var_ternary_11 = glass_lens_footprint(param_var_distance_3, param_var_edge_3, param_var_strength_1, param_var_normalX_3, param_var_normalY_1, param_var_localX_1, param_var_localY_1, param_var_width_5, param_var_height_5);
        }
        else
        {
            temp_var_ternary_11 = 1.0;
        }
        float footprint = temp_var_ternary_11;
        float param_var_blurRadius = diffusionRadius;
        float param_var_band = band;
        float diffusion = glass_rim_diffusion(param_var_blurRadius, param_var_band);
        bool temp_var_logical_15 = true;
        if (!(strength > 0.0))
        {
            temp_var_logical_15 = diffusionRadius > 0.5;
        }
        bool opticalTone = temp_var_logical_15;
        bool temp_var_logical_16 = false;
        if (!opticalTone)
        {
            temp_var_logical_16 = !paintedGlass;
        }
        float4 temp_var_ternary_12;
        if (temp_var_logical_16)
        {
            float2 param_var_coord = samplePoint;
            bool param_var_readScratch_2 = false;
            temp_var_ternary_12 = blur_input_color_at(param_var_coord, param_var_readScratch_2, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        else
        {
            float2 param_var_samplePoint = samplePoint;
            float param_var_radius_4 = radius;
            float param_var_diffusion = diffusion;
            bool param_var_painted = paintedGlass;
            bool param_var_preserveColour = preserveColour;
            float2 param_var_normal = opticalNormal;
            float param_var_footprint = footprint;
            temp_var_ternary_12 = liquid_backdrop(param_var_samplePoint, param_var_radius_4, param_var_diffusion, param_var_painted, param_var_preserveColour, param_var_normal, param_var_footprint, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        source = temp_var_ternary_12;
        float spread = float((pc.data.z >> (7u & 31u)) & 127u) / 127.0;
        float temp_var_ternary_13;
        if (compactLens)
        {
            float temp_var_ternary_14;
            if (sliderLens)
            {
                temp_var_ternary_14 = 1.25;
            }
            else
            {
                temp_var_ternary_14 = 1.0;
            }
            temp_var_ternary_13 = (((((lensPresence * spread) * fast::clamp(shortSide * 0.07500000298023223876953125, 1.39999997615814208984375, 3.0)) * band) * sqrt(band)) * mix(0.449999988079071044921875, 1.0, rimTaper)) * temp_var_ternary_14;
        }
        else
        {
            float param_var_amount_1 = spread;
            temp_var_ternary_13 = (glass_dispersion_strength(param_var_amount_1) * band) * (1.0 - (diffusion * 0.75));
        }
        float dispersion = temp_var_ternary_13;
        if (dispersion > 0.0)
        {
            float2 param_var_samplePoint_1 = samplePoint + (opticalNormal * dispersion);
            float param_var_radius_5 = radius;
            float param_var_diffusion_1 = diffusion;
            bool param_var_painted_1 = paintedGlass;
            bool param_var_preserveColour_1 = preserveColour;
            float2 param_var_normal_1 = opticalNormal;
            float param_var_footprint_1 = footprint;
            source.x = liquid_backdrop(param_var_samplePoint_1, param_var_radius_5, param_var_diffusion_1, param_var_painted_1, param_var_preserveColour_1, param_var_normal_1, param_var_footprint_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).x;
            float2 param_var_samplePoint_2 = samplePoint - (opticalNormal * dispersion);
            float param_var_radius_6 = radius;
            float param_var_diffusion_2 = diffusion;
            bool param_var_painted_2 = paintedGlass;
            bool param_var_preserveColour_2 = preserveColour;
            float2 param_var_normal_2 = opticalNormal;
            float param_var_footprint_2 = footprint;
            source.z = liquid_backdrop(param_var_samplePoint_2, param_var_radius_6, param_var_diffusion_2, param_var_painted_2, param_var_preserveColour_2, param_var_normal_2, param_var_footprint_2, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).z;
        }
        bool temp_var_logical_17 = false;
        if (!paintedGlass)
        {
            temp_var_logical_17 = !preserveColour;
        }
        bool temp_var_logical_18 = false;
        if (temp_var_logical_17)
        {
            temp_var_logical_18 = opticalTone;
        }
        if (temp_var_logical_18)
        {
            float3 param_var_colour = source.xyz;
            float3 _1516 = mix(source.xyz, liquid_tone(param_var_colour), float3(1.0 - ((0.5 * band) * band)));
            source = float4(_1516.x, _1516.y, _1516.z, source.w);
        }
        bool temp_var_logical_19 = false;
        if (compactLens)
        {
            temp_var_logical_19 = _distance > ((-5.0) * rimWidth);
        }
        if (temp_var_logical_19)
        {
            float rim = (lensPresence * float((pc.data.z >> (14u & 31u)) & 127u)) / 127.0;
            float param_var_distance_4 = _distance;
            float param_var_width_6 = rimWidth;
            float param_var_normalX_4 = normal.x;
            float param_var_normalY_2 = normal.y;
            float param_var_strength_2 = rim;
            float param_var_light = 1.0;
            bool param_var_painted_3 = false;
            float highlight;
            float shade;
            glass_rim_response(param_var_distance_4, param_var_width_6, param_var_normalX_4, param_var_normalY_2, param_var_strength_2, param_var_light, param_var_painted_3, highlight, shade);
            float luminance = dot(source.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
            float3 _1559 = source.xyz * (1.0 - (shade * mix(0.3499999940395355224609375, 0.85000002384185791015625, luminance)));
            source = float4(_1559.x, _1559.y, _1559.z, source.w);
            float3 _1573 = source.xyz + (precise::max(float3(1.0) - source.xyz, float3(0.0)) * (highlight * mix(1.25, 0.85000002384185791015625, luminance)));
            source = float4(_1573.x, _1573.y, _1573.z, source.w);
        }
        else
        {
            if (_distance > ((-5.0) * rimWidth))
            {
                float phase = (float((pc.data.z >> (21u & 31u)) & 255u) / 255.0) * 6.283185482025146484375;
                float temp_var_ternary_15;
                if ((pc.data.y & 8192u) != 0u)
                {
                    temp_var_ternary_15 = 1.0;
                }
                else
                {
                    temp_var_ternary_15 = 0.699999988079071044921875 + (0.300000011920928955078125 * cos((phase + (((p_1.x - pc.rect.x) / precise::max(pc.rect.z, 1.0)) * 3.1415927410125732421875)) + (normal.y * 0.800000011920928955078125)));
                }
                float light = temp_var_ternary_15;
                float rim_1 = float((pc.data.z >> (14u & 31u)) & 127u) / 127.0;
                float param_var_distance_5 = _distance;
                float param_var_width_7 = rimWidth;
                float param_var_normalX_5 = normal.x;
                float param_var_normalY_3 = normal.y;
                float param_var_strength_3 = rim_1;
                float param_var_light_1 = light;
                bool param_var_painted_4 = paintedGlass;
                float highlight_1;
                float shade_1;
                glass_rim_response(param_var_distance_5, param_var_width_7, param_var_normalX_5, param_var_normalY_3, param_var_strength_3, param_var_light_1, param_var_painted_4, highlight_1, shade_1);
                float3 _1643 = source.xyz * (1.0 - shade_1);
                source = float4(_1643.x, _1643.y, _1643.z, source.w);
                if (highlight_1 > 0.001000000047497451305389404296875)
                {
                    float reach = precise::min(shortSide * 1.60000002384185791015625, 120.0);
                    float spread_1 = precise::min(shortSide * 0.4000000059604644775390625, 24.0);
                    float2 tangent = float2(-normal.y, normal.x);
                    float3 nearby = float3(0.0);
                    float temp_var_ternary_16;
                    float temp_var_ternary_17;
                    for (int row = 0; row < 3; row++)
                    {
                        if (row == 1)
                        {
                            temp_var_ternary_16 = 0.5;
                        }
                        else
                        {
                            temp_var_ternary_16 = 0.25;
                        }
                        float radialWeight = temp_var_ternary_16;
                        float2 centre = float2(pixel) + ((normal * reach) * (0.1500000059604644775390625 + (0.3499999940395355224609375 * float(row))));
                        for (int column = 0; column < 3; column++)
                        {
                            if (column == 1)
                            {
                                temp_var_ternary_17 = 0.5;
                            }
                            else
                            {
                                temp_var_ternary_17 = 0.25;
                            }
                            float weight = radialWeight * temp_var_ternary_17;
                            float2 param_var_coord_1 = centre + ((tangent * spread_1) * float(column - 1));
                            bool param_var_readScratch_3 = false;
                            nearby += (blur_input_color_at(param_var_coord_1, param_var_readScratch_3, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).xyz * weight);
                        }
                    }
                    float energy = precise::max(nearby.x, precise::max(nearby.y, nearby.z));
                    float3 rimColour = mix(float3(1.0), nearby / float3(precise::max(energy, 9.9999997473787516355514526367188e-05)), float3(smoothstep(0.0, 0.180000007152557373046875, energy) * 0.949999988079071044921875)) * mix(0.85000002384185791015625, 1.0, smoothstep(0.0, 0.64999997615814208984375, energy));
                    if (paintedGlass)
                    {
                        rimColour = mix(rimColour, precise::min((source.xyz * 1.12000000476837158203125) + float3(0.07999999821186065673828125), float3(1.0)), float3(0.819999992847442626953125));
                    }
                    float chroma = precise::max(source.x, precise::max(source.y, source.z)) - precise::min(source.x, precise::min(source.y, source.z));
                    float temp_var_ternary_18;
                    if (paintedGlass)
                    {
                        temp_var_ternary_18 = smoothstep(0.64999997615814208984375, 0.87999999523162841796875, dot(source.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875))) * (1.0 - smoothstep(0.07999999821186065673828125, 0.180000007152557373046875, chroma));
                    }
                    else
                    {
                        temp_var_ternary_18 = 0.0;
                    }
                    float lightFinish = temp_var_ternary_18;
                    float temp_var_ternary_19;
                    if (paintedGlass)
                    {
                        temp_var_ternary_19 = mix(1.0, 1.17999994754791259765625, lightFinish);
                    }
                    else
                    {
                        temp_var_ternary_19 = 2.2000000476837158203125;
                    }
                    float reflectionWhite = temp_var_ternary_19;
                    float3 _1799 = source.xyz + ((precise::max(float3(reflectionWhite) - source.xyz, float3(0.0)) * rimColour) * highlight_1);
                    source = float4(_1799.x, _1799.y, _1799.z, source.w);
                }
            }
        }
    }
    else
    {
        int2 param_var_pixel_12 = pixel;
        uint param_var_passIndex_2 = passIndex;
        bool param_var_perpendicular_2 = true;
        float2 param_var_axis_2 = blur_axis(param_var_passIndex_2, param_var_perpendicular_2);
        float param_var_radius_7 = radius;
        bool param_var_readScratch_4 = true;
        source = sample_axis_blur(param_var_pixel_12, param_var_axis_2, param_var_radius_7, param_var_readScratch_4, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    float2 param_var_pixel_13 = p_1;
    float gradientAlpha = blur_gradient_alpha_factor(param_var_pixel_13, pc);
    if (pc.effect0.z > 0.5)
    {
        uiBlurSurface.write(source, uint2(uint2(pixel)));
        return;
    }
    float4 blurred_2 = float4(source.xyz, fast::clamp(((source.w * pc.effect0.w) * mask) * gradientAlpha, 0.0, 1.0));
    if (blurred_2.w <= 0.001000000047497451305389404296875)
    {
        return;
    }
    spvImageFence(uiBlurSurface);
    float4 dst_2 = uiBlurSurface.read(uint2(uint2(pixel)));
    float4 param_var_dst_2 = dst_2;
    float4 param_var_src_2 = blurred_2;
    uiBlurSurface.write(blend_over(param_var_dst_2, param_var_src_2), uint2(uint2(pixel)));
}

kernel void blur_2d_comp(constant type_ConstantBuffer_Renderer2DConstants& pc [[buffer(0)]], texture2d<float, access::read_write> sceneColorBuffer [[texture(0)]], texture2d<float> uiStaticSurface [[texture(1)]], texture2d<float> uiExternalBackdropSurface [[texture(2)]], texture2d<float, access::read_write> tempSurface [[texture(3)]], texture2d<float, access::read_write> uiBlurSurface [[texture(4)]], uint3 gl_NumWorkGroups [[threadgroups_per_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    spvUnsafeArray<float, 21> _253 = spvUnsafeArray<float, 21>({ -1.0, -0.89999997615814208984375, -0.800000011920928955078125, -0.699999988079071044921875, -0.60000002384185791015625, -0.5, -0.4000000059604644775390625, -0.300000011920928955078125, -0.20000000298023223876953125, -0.100000001490116119384765625, 0.0, 0.100000001490116119384765625, 0.20000000298023223876953125, 0.300000011920928955078125, 0.4000000059604644775390625, 0.5, 0.60000002384185791015625, 0.699999988079071044921875, 0.800000011920928955078125, 0.89999997615814208984375, 1.0 });
    spvUnsafeArray<float, 21> glassBlurOffsets = _253;
    spvUnsafeArray<float, 21> _254 = spvUnsafeArray<float, 21>({ 0.0199999995529651641845703125, 0.0390000008046627044677734375, 0.07400000095367431640625, 0.13500000536441802978515625, 0.236000001430511474609375, 0.3860000073909759521484375, 0.60699999332427978515625, 0.800000011920928955078125, 0.94599997997283935546875, 0.986000001430511474609375, 1.0, 0.986000001430511474609375, 0.94599997997283935546875, 0.800000011920928955078125, 0.60699999332427978515625, 0.3860000073909759521484375, 0.236000001430511474609375, 0.13500000536441802978515625, 0.07400000095367431640625, 0.0390000008046627044677734375, 0.0199999995529651641845703125 });
    spvUnsafeArray<float, 21> glassBlurWeights = _254;
    spvUnsafeArray<float, 41> _255 = spvUnsafeArray<float, 41>({ -1.0, -0.949999988079071044921875, -0.89999997615814208984375, -0.85000002384185791015625, -0.800000011920928955078125, -0.75, -0.699999988079071044921875, -0.64999997615814208984375, -0.60000002384185791015625, -0.550000011920928955078125, -0.5, -0.449999988079071044921875, -0.4000000059604644775390625, -0.3499999940395355224609375, -0.300000011920928955078125, -0.25, -0.20000000298023223876953125, -0.1500000059604644775390625, -0.100000001490116119384765625, -0.0500000007450580596923828125, 0.0, 0.0500000007450580596923828125, 0.100000001490116119384765625, 0.1500000059604644775390625, 0.20000000298023223876953125, 0.25, 0.300000011920928955078125, 0.3499999940395355224609375, 0.4000000059604644775390625, 0.449999988079071044921875, 0.5, 0.550000011920928955078125, 0.60000002384185791015625, 0.64999997615814208984375, 0.699999988079071044921875, 0.75, 0.800000011920928955078125, 0.85000002384185791015625, 0.89999997615814208984375, 0.949999988079071044921875, 1.0 });
    spvUnsafeArray<float, 41> glassForegroundBlurOffsets = _255;
    spvUnsafeArray<float, 41> _256 = spvUnsafeArray<float, 41>({ 0.017999999225139617919921875, 0.02700000070035457611083984375, 0.0390000008046627044677734375, 0.056000001728534698486328125, 0.076999999582767486572265625, 0.104999996721744537353515625, 0.1410000026226043701171875, 0.185000002384185791015625, 0.23700000345706939697265625, 0.2980000078678131103515625, 0.3680000007152557373046875, 0.444999992847442626953125, 0.527000010013580322265625, 0.612999975681304931640625, 0.698000013828277587890625, 0.778999984264373779296875, 0.8519999980926513671875, 0.913999974727630615234375, 0.961000025272369384765625, 0.9900000095367431640625, 1.0, 0.9900000095367431640625, 0.961000025272369384765625, 0.913999974727630615234375, 0.8519999980926513671875, 0.778999984264373779296875, 0.698000013828277587890625, 0.612999975681304931640625, 0.527000010013580322265625, 0.444999992847442626953125, 0.3680000007152557373046875, 0.2980000078678131103515625, 0.23700000345706939697265625, 0.185000002384185791015625, 0.1410000026226043701171875, 0.104999996721744537353515625, 0.076999999582767486572265625, 0.056000001728534698486328125, 0.0390000008046627044677734375, 0.02700000070035457611083984375, 0.017999999225139617919921875 });
    spvUnsafeArray<float, 41> glassForegroundBlurWeights = _256;
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, gl_NumWorkGroups, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
}
