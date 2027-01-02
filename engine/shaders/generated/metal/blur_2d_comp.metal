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

struct LiquidUnionFields
{
    float2 firstSize;
    float2 secondSize;
    float firstRadius;
    float secondRadius;
    float first;
    float second;
    float gap;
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
float liquid_union_taper(thread const float& encoded)
{
    return floor(encoded * 0.25) / 128.0;
}

static inline __attribute__((always_inline))
float liquid_union_width(thread const float& encoded)
{
    return encoded - (4.0 * floor(encoded * 0.25));
}

static inline __attribute__((always_inline))
float sd_rounded_box(thread const float2& p, thread const float2& halfSize, thread const float& radius)
{
    float2 q = abs(p) - precise::max(halfSize - float2(radius), float2(0.0));
    return (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
}

static inline __attribute__((always_inline))
LiquidUnionFields liquid_union_fields(thread const float2& pixel, thread const float4& bounds, thread const float4& first, thread float4& second)
{
    float param_var_encoded = second.z;
    float taper = liquid_union_taper(param_var_encoded);
    float param_var_encoded_1 = second.z;
    second.z = liquid_union_width(param_var_encoded_1);
    LiquidUnionFields fields;
    fields.firstSize = first.zw * bounds.zw;
    fields.secondSize = second.zw * bounds.zw;
    float2 firstCentre = bounds.xy + ((first.xy + (first.zw * 0.5)) * bounds.zw);
    float2 secondCentre = bounds.xy + ((second.xy + (second.zw * 0.5)) * bounds.zw);
    fields.firstRadius = precise::min(fields.firstSize.x, fields.firstSize.y) * 0.5;
    float full = precise::min(fields.secondSize.x, fields.secondSize.y) * 0.5;
    fields.secondRadius = mix(full, precise::min(full, bounds.z * 0.119999997317790985107421875), smoothstep(0.4799999892711639404296875, 0.819999992847442626953125, second.z));
    float2 param_var_p = pixel - firstCentre;
    float2 param_var_halfSize = fields.firstSize * 0.5;
    float param_var_radius = fields.firstRadius;
    fields.first = sd_rounded_box(param_var_p, param_var_halfSize, param_var_radius);
    float2 local = pixel - secondCentre;
    float temp_var_ternary;
    if (firstCentre.y > secondCentre.y)
    {
        temp_var_ternary = 1.0;
    }
    else
    {
        temp_var_ternary = -1.0;
    }
    float facing = temp_var_ternary;
    float along = fast::clamp(((local.y * facing) / precise::max(fields.secondSize.y, 0.001000000047497451305389404296875)) + 0.5, 0.0, 1.0);
    float narrow = 1.0 - ((taper * along) * along);
    local.x /= narrow;
    float2 param_var_p_1 = local;
    float2 param_var_halfSize_1 = fields.secondSize * 0.5;
    float param_var_radius_1 = fields.secondRadius;
    fields.second = sd_rounded_box(param_var_p_1, param_var_halfSize_1, param_var_radius_1) * narrow;
    float2 separation = abs(firstCentre - secondCentre) - ((fields.firstSize + fields.secondSize) * 0.5);
    fields.gap = precise::max(separation.x, separation.y);
    return fields;
}

static inline __attribute__((always_inline))
float sd_liquid_union(thread const float2& pixel, thread const float4& bounds, thread const float4& first, thread const float4& second)
{
    float2 param_var_pixel = pixel;
    float4 param_var_bounds = bounds;
    float4 param_var_first = first;
    float4 param_var_second = second;
    LiquidUnionFields _4698 = liquid_union_fields(param_var_pixel, param_var_bounds, param_var_first, param_var_second);
    LiquidUnionFields fields = _4698;
    if (fields.firstRadius < 0.25)
    {
        return fields.second;
    }
    if (fields.secondRadius < 0.25)
    {
        return fields.first;
    }
    float radius = precise::min(fields.firstRadius, fields.secondRadius);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.319999992847442626953125, fields.gap);
    float reach = precise::max(0.00999999977648258209228515625, (radius * 2.0) * proximity);
    float blend = precise::max(reach - abs(fields.first - fields.second), 0.0) / reach;
    return precise::min(fields.first, fields.second) - (((reach * blend) * blend) * 0.25);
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
float liquid_short_side(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.x & 255u) != 11u)
    {
        return precise::min(pc.rect.z, pc.rect.w);
    }
    float param_var_encoded = pc.effect1.z;
    return precise::max(precise::min(pc.uvRect.z * pc.rect.z, pc.uvRect.w * pc.rect.w), precise::min(liquid_union_width(param_var_encoded) * pc.rect.z, pc.effect1.w * pc.rect.w));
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
    uint2 _3542 = uint2(uiBlurSurface.get_width(), uiBlurSurface.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _3542.x;
    screenSizeDimensions.y = _3542.y;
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
float4 liquid_diffuse(thread const float2& samplePoint, thread const float& radius, thread const float2& axis, thread const bool& readScratch, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    int reach = int(ceil(radius * 0.4000000059604644775390625));
    float falloff = (-3.125) / (radius * radius);
    float2 param_var_coord = samplePoint;
    bool param_var_readScratch = readScratch;
    float4 centre = blur_input_color_at(param_var_coord, param_var_readScratch, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    float3 colour = centre.xyz * centre.w;
    float alpha = centre.w;
    float total = 1.0;
    for (int tap = 1; tap <= reach; tap++)
    {
        float offset = (float(tap) * 2.0) - 0.5;
        float weight = 2.0 * exp((falloff * offset) * offset);
        for (int direction = -1; direction <= 1; direction += 2)
        {
            float2 param_var_coord_1 = samplePoint + (axis * (offset * float(direction)));
            bool param_var_readScratch_1 = readScratch;
            float4 value = blur_input_color_at(param_var_coord_1, param_var_readScratch_1, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
            colour += (value.xyz * (value.w * weight));
            alpha += (value.w * weight);
            total += weight;
        }
    }
    return float4(colour / float3(precise::max(alpha, 9.9999997473787516355514526367188e-05)), alpha / total);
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
float3 liquid_union_lens(thread const float2& pixel, thread const float4& bounds, thread const float4& first, thread const float4& second)
{
    float2 param_var_pixel = pixel;
    float4 param_var_bounds = bounds;
    float4 param_var_first = first;
    float4 param_var_second = second;
    LiquidUnionFields _4771 = liquid_union_fields(param_var_pixel, param_var_bounds, param_var_first, param_var_second);
    LiquidUnionFields fields = _4771;
    float3 firstLens = float3(fields.firstSize, fields.firstRadius);
    float3 secondLens = float3(fields.secondSize, fields.secondRadius);
    if (fields.firstRadius < 0.25)
    {
        return secondLens;
    }
    if (fields.secondRadius < 0.25)
    {
        return firstLens;
    }
    float reach = precise::max(precise::min(fields.firstRadius, fields.secondRadius), 0.5);
    return mix(firstLens, secondLens, float3(smoothstep(-reach, reach, fields.first - fields.second)));
}

static inline __attribute__((always_inline))
float3 liquid_lens_shape(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float3 temp_var_ternary;
    if ((pc.data.x & 255u) == 11u)
    {
        float2 param_var_pixel = pixel;
        float4 param_var_bounds = pc.rect;
        float4 param_var_first = pc.uvRect;
        float4 param_var_second = pc.effect1;
        temp_var_ternary = liquid_union_lens(param_var_pixel, param_var_bounds, param_var_first, param_var_second);
    }
    else
    {
        temp_var_ternary = float3(pc.rect.zw, pc.effect0.y);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float glass_clamp(thread const float& value, thread const float& low, thread const float& high)
{
    return precise::min(precise::max(value, low), high);
}

static inline __attribute__((always_inline))
float glass_clarity(thread const float& blurRadius)
{
    float param_var_value = blurRadius / 11.6000003814697265625;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    return 1.0 - glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_edge_thickness(thread const float& width, thread const float& height, thread const float& clarity, thread const float& scale)
{
    return precise::max(precise::min(precise::min(width, height) * (0.25 + (0.10999999940395355224609375 * clarity)), 20.0 * scale), 1.0);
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
    float param_var_value = 1.0 + (_distance / precise::max(edge, 1.0));
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
void glass_corner_normal(thread const float& localX, thread const float& localY, thread const float& width, thread const float& height, thread const float& radius, thread const float& contourX, thread const float& contourY, thread float& normalX, thread float& normalY)
{
    float turn = precise::min(radius * 1.52866494655609130859375, precise::min(width, height) * 0.5);
    float param_var_value = localX;
    float param_var_low = turn;
    float param_var_high = width - turn;
    float x = localX - glass_clamp(param_var_value, param_var_low, param_var_high);
    float param_var_value_1 = localY;
    float param_var_low_1 = turn;
    float param_var_high_1 = height - turn;
    float y = localY - glass_clamp(param_var_value_1, param_var_low_1, param_var_high_1);
    float reach = sqrt((x * x) + (y * y));
    float temp_var_ternary;
    if (reach > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary = x / reach;
    }
    else
    {
        temp_var_ternary = contourX;
    }
    normalX = temp_var_ternary;
    float temp_var_ternary_1;
    if (reach > 9.9999997473787516355514526367188e-05)
    {
        temp_var_ternary_1 = y / reach;
    }
    else
    {
        temp_var_ternary_1 = contourY;
    }
    normalY = temp_var_ternary_1;
}

static inline __attribute__((always_inline))
float glass_refraction_strength(thread const float& width, thread const float& height, thread const float& amount, thread const float& clarity, thread const float& scale)
{
    float depth = precise::min(precise::min(width, height) * (0.5 + (0.1500000059604644775390625 * clarity)), 60.0 * scale);
    float param_var_value = amount;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    return (depth * glass_clamp(param_var_value, param_var_low, param_var_high)) / 0.699999988079071044921875;
}

static inline __attribute__((always_inline))
float glass_knob_offset(thread const float& _distance, thread const float& shortSide)
{
    float param_var_value = 1.0 + (_distance / precise::max(shortSide * 0.17700000107288360595703125, 1.0));
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float band = glass_clamp(param_var_value, param_var_low, param_var_high);
    return ((-shortSide) * 0.3300000131130218505859375) * (1.0 - sqrt(precise::max(1.0 - (band * band), 0.0)));
}

static inline __attribute__((always_inline))
float glass_ramp(thread const float& low, thread const float& high, thread const float& value)
{
    float param_var_value = (value - low) / (high - low);
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float fraction = glass_clamp(param_var_value, param_var_low, param_var_high);
    return (fraction * fraction) * (3.0 - (2.0 * fraction));
}

static inline __attribute__((always_inline))
float glass_magnifier_offset(thread const float& _distance, thread const float& shortSide, thread const float& channel)
{
    float param_var_value = (-_distance) / precise::max(shortSide, 1.0);
    float param_var_low = 0.0;
    float param_var_high = 0.5;
    float depth = glass_clamp(param_var_value, param_var_low, param_var_high);
    float param_var_low_1 = 0.100000001490116119384765625;
    float param_var_high_1 = 0.189999997615814208984375;
    float param_var_value_1 = depth;
    float split = channel * (1.0 - glass_ramp(param_var_low_1, param_var_high_1, param_var_value_1));
    depth = precise::max(depth + (0.0089999996125698089599609375 * split), 0.0);
    float param_var_value_2 = depth / 0.0949999988079071044921875;
    float param_var_low_2 = 0.0;
    float param_var_high_2 = 1.0;
    float inner = 1.0 - glass_clamp(param_var_value_2, param_var_low_2, param_var_high_2);
    float shoulder = 1.0 - ((inner * inner) * sqrt(inner));
    return (((shortSide * 0.19869999587535858154296875) * exp((-3.480000019073486328125) * depth)) * shoulder) * (1.0 - (0.039999999105930328369140625 * split));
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
    float travel = strength * (1.0 - sqrt(precise::max(1.0 - (band * band), 0.0)));
    offsetX = (-normalX) * travel;
    offsetY = (-normalY) * travel;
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
    float param_var_high = 8.0;
    return glass_clamp(param_var_value, param_var_low, param_var_high);
}

static inline __attribute__((always_inline))
float glass_rim_diffusion(thread const float& blurRadius, thread const float& band)
{
    float param_var_value = (blurRadius - 0.5) / 17.5;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float spread = glass_clamp(param_var_value, param_var_low, param_var_high);
    float frost = ((spread * spread) * (3.0 - (2.0 * spread))) * (1.0 - ((0.819999992847442626953125 * band) * band));
    return (frost * frost) * frost;
}

static inline __attribute__((always_inline))
float glass_panel_diffusion(thread const float& blurRadius, thread const float& band, thread const float& shortSide, thread const float& scale)
{
    float param_var_blurRadius = blurRadius;
    float param_var_band = band;
    float diffusion = glass_rim_diffusion(param_var_blurRadius, param_var_band);
    float param_var_low = 60.0;
    float param_var_high = 165.0;
    float param_var_value = shortSide / scale;
    float param_var_blurRadius_1 = blurRadius;
    float frost = (0.829999983310699462890625 * glass_ramp(param_var_low, param_var_high, param_var_value)) * (1.0 - glass_clarity(param_var_blurRadius_1));
    return diffusion + ((1.0 - diffusion) * frost);
}

static inline __attribute__((always_inline))
float4 liquid_backdrop(thread const float2& samplePoint, thread const float& radius, thread const float& diffusion, thread const bool& painted, thread const bool& preserveColour, thread const float2& normal, thread const float& footprint, thread const float4& wide, thread spvUnsafeArray<float, 21>& glassBlurOffsets, thread spvUnsafeArray<float, 21>& glassBlurWeights, thread spvUnsafeArray<float, 41>& glassForegroundBlurOffsets, thread spvUnsafeArray<float, 41>& glassForegroundBlurWeights, texture2d<float, access::read_write> sceneColorBuffer, texture2d<float, access::read_write> tempSurface, texture2d<float, access::read_write> uiBlurSurface, texture2d<float> uiStaticSurface, texture2d<float> uiExternalBackdropSurface, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool temp_var_logical = false;
    if (!painted)
    {
        temp_var_logical = diffusion <= 0.0;
    }
    bool temp_var_logical_1 = false;
    if (temp_var_logical)
    {
        temp_var_logical_1 = footprint <= 1.0;
    }
    if (temp_var_logical_1)
    {
        float2 param_var_coord = samplePoint;
        bool param_var_readScratch = false;
        return blur_input_color_at(param_var_coord, param_var_readScratch, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    if (painted)
    {
        float2 param_var_pixelCoord = samplePoint;
        float2 param_var_axis = float2(0.0, 1.0);
        float param_var_radius = radius;
        bool param_var_readScratch_1 = true;
        return sample_axis_blur_at(param_var_pixelCoord, param_var_axis, param_var_radius, param_var_readScratch_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    if (diffusion >= 0.999000012874603271484375)
    {
        return wide;
    }
    float2 temp_var_ternary;
    if (dot(normal, normal) > 0.00999999977648258209228515625)
    {
        temp_var_ternary = normal;
    }
    else
    {
        temp_var_ternary = float2(0.0, 1.0);
    }
    float2 across = temp_var_ternary;
    float2 temp_var_ternary_1;
    if (diffusion > 0.0)
    {
        temp_var_ternary_1 = float2(-across.y, across.x) * 0.5;
    }
    else
    {
        temp_var_ternary_1 = float2(0.0);
    }
    float2 along = temp_var_ternary_1;
    float4 detail = float4(0.0);
    for (int tap = 0; tap < 4; tap++)
    {
        float2 param_var_coord_1 = (samplePoint + (across * (((float(tap) - 1.5) * 0.25) * footprint))) + (along * float(((tap - 2 * (tap / 2)) * 2) - 1));
        bool param_var_readScratch_2 = false;
        detail += blur_input_color_at(param_var_coord_1, param_var_readScratch_2, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    detail *= 0.25;
    if (diffusion <= 0.0)
    {
        return detail;
    }
    if (!preserveColour)
    {
        float3 _3790 = mix(detail.xyz, precise::min(detail.xyz, wide.xyz), float3(0.699999988079071044921875));
        detail = float4(_3790.x, _3790.y, _3790.z, detail.w);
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
float glass_magnifier_spread(thread const float& _distance, thread const float& shortSide)
{
    float param_var_value = (-_distance) / precise::max(shortSide, 1.0);
    float param_var_low = 0.0;
    float param_var_high = 0.5;
    float depth = glass_clamp(param_var_value, param_var_low, param_var_high);
    return (shortSide * 0.056000001728534698486328125) * precise::max(1.0 - (depth / 0.20000000298023223876953125), 0.0);
}

static inline __attribute__((always_inline))
float liquid_surround(thread const float& _distance, thread const float& rim, thread const float& clarity)
{
    return ((0.60000002384185791015625 - (0.60000002384185791015625 * clarity)) * fast::clamp(1.0 + (_distance * 0.5), 0.0, 1.0)) * fast::clamp(rim / 0.60000002384185791015625, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float glass_panel_tone(thread const float& shortSide, thread const float& scale)
{
    float param_var_low = 60.0;
    float param_var_high = 108.0;
    float param_var_value = shortSide / scale;
    return glass_ramp(param_var_low, param_var_high, param_var_value);
}

static inline __attribute__((always_inline))
float glass_regular_tone(thread const float& luminance, thread const float& panel)
{
    float param_var_value = luminance;
    float param_var_low = 0.0;
    float param_var_high = 1.0;
    float bounded = glass_clamp(param_var_value, param_var_low, param_var_high);
    float control = bounded * (0.9900000095367431640625 - (0.38999998569488525390625 * bounded));
    float large = bounded * (0.85000002384185791015625 - (bounded * (0.2060000002384185791015625 + (0.19900000095367431640625 * bounded))));
    return ((0.125 + control) + ((large - control) * panel)) + (precise::max(luminance - 1.0, 0.0) * 0.20999999344348907470703125);
}

static inline __attribute__((always_inline))
float3 liquid_tone(thread const float3& colour, thread const float& clarity, thread const float& panel)
{
    float luminance = dot(colour, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
    float bounded = fast::clamp(luminance, 0.0, 1.0);
    float param_var_luminance = luminance;
    float param_var_panel = panel;
    float mapped = mix(glass_regular_tone(param_var_luminance, param_var_panel), 0.125 + (luminance * 0.953999996185302734375), clarity);
    float chroma = mix(mix(1.28999996185302734375 - (0.38999998569488525390625 * bounded), 1.269999980926513671875 - (0.5 * bounded), panel), 0.89999997615814208984375, clarity);
    return precise::max(float3(mapped) + ((colour - float3(luminance)) * chroma), float3(0.0));
}

static inline __attribute__((always_inline))
void glass_rim_response(thread const float& _distance, thread const float& width, thread const float& normalX, thread const float& normalY, thread const float& strength, thread const float& light, thread const bool& painted, thread float& highlight, thread float& shade)
{
    float depth = (-_distance) / width;
    float side = normalX * normalX;
    if (painted)
    {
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
        float coreDistance = depth - 0.949999988079071044921875;
        float core = exp(((-coreDistance) * coreDistance) / 0.689999997615814208984375);
        float shoulder = depth - 1.64999997615814208984375;
        float soft = exp(((-shoulder) * shoulder) / 2.650000095367431640625);
        float edgeDistance = depth - 0.20000000298023223876953125;
        float contour = exp(((-edgeDistance) * edgeDistance) / 0.5099999904632568359375);
        highlight = (strength * light) * (((0.550000011920928955078125 * direction) * core) + ((0.026000000536441802978515625 + (0.090999998152256011962890625 * direction)) * soft));
        shade = strength * (((0.2700000107288360595703125 + (0.12999999523162841796875 * side)) * contour) + ((0.064999997615814208984375 * side) * soft));
        return;
    }
    float inside = precise::max(depth, 0.0);
    float upright = normalY * normalY;
    float param_var_value_2 = (inside - 0.20000000298023223876953125) / 1.10000002384185791015625;
    float param_var_low_2 = 0.0;
    float param_var_high_2 = 1.0;
    float falloff = glass_clamp(param_var_value_2, param_var_low_2, param_var_high_2);
    float param_var_value_3 = 1.0 - (inside / 7.5);
    float param_var_low_3 = 0.0;
    float param_var_high_3 = 1.0;
    float fade = glass_clamp(param_var_value_3, param_var_low_3, param_var_high_3);
    float core_1 = ((0.790000021457672119140625 * upright) * sqrt(upright)) * (1.0 - ((falloff * falloff) * (3.0 - (2.0 * falloff))));
    float tail = (((((0.22300000488758087158203125 * upright) * upright) * upright) * upright) * fade) * fade;
    highlight = ((strength * light) * (core_1 + tail)) / 0.60000002384185791015625;
    shade = (((strength * 0.64999997615814208984375) * side) * side) * exp(((-inside) * inside) / 0.36000001430511474609375);
}

static inline __attribute__((always_inline))
float glass_thumb_shade(thread const float& _distance, thread const float& width, thread const float& normalX, thread const float& strength)
{
    float offset = (((-_distance) / width) - 0.25) / 0.519999980926513671875;
    return (((strength / 0.60000002384185791015625) * 0.36000001430511474609375) * sqrt(normalX * normalX)) * exp((-offset) * offset);
}

static inline __attribute__((always_inline))
float3 liquid_highlight(thread const float3& colour, thread const float& amount, thread const float& clarity)
{
    return colour + (mix(float3(0.23999999463558197021484375), float3(0.3319999873638153076171875) + (colour * 0.573000013828277587890625), float3(clarity)) * amount);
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
    uint2 _670 = uint2(uiBlurSurface.get_width(), uiBlurSurface.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _670.x;
    screenSizeDimensions.y = _670.y;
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
        radius = precise::max(radius, precise::min(liquid_short_side(pc) * 0.5, 28.5));
    }
    uint passIndex = blur_pass_index(pc);
    if ((pc.data.y & 131072u) != 0u)
    {
        bool temp_var_logical_8 = false;
        if (liquidMaterial)
        {
            temp_var_logical_8 = !paintedMaterial;
        }
        bool temp_var_logical_9 = false;
        if (temp_var_logical_8)
        {
            temp_var_logical_9 = diffusionRadius > 0.5;
        }
        float4 temp_var_ternary_3;
        if (temp_var_logical_9)
        {
            float2 param_var_samplePoint = float2(pixel);
            float param_var_radius = radius;
            float2 param_var_axis = float2(1.0, 0.0);
            bool param_var_readScratch = false;
            temp_var_ternary_3 = liquid_diffuse(param_var_samplePoint, param_var_radius, param_var_axis, param_var_readScratch, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        else
        {
            int2 param_var_pixel_3 = pixel;
            uint param_var_passIndex = passIndex;
            bool param_var_perpendicular = false;
            float2 param_var_axis_1 = blur_axis(param_var_passIndex, param_var_perpendicular);
            float param_var_radius_1 = radius;
            bool param_var_readScratch_1 = false;
            temp_var_ternary_3 = sample_axis_blur(param_var_pixel_3, param_var_axis_1, param_var_radius_1, param_var_readScratch_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        tempSurface.write(temp_var_ternary_3, uint2(uint2(pixel)));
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
        float2 param_var_axis_2 = blur_axis(param_var_passIndex_1, param_var_perpendicular_1);
        float param_var_radius_2 = radius;
        bool param_var_readScratch_2 = true;
        float4 blurred = sample_axis_blur(param_var_pixel_4, param_var_axis_2, param_var_radius_2, param_var_readScratch_2, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        float y = float(pixel.y) + 0.5;
        if (pc.color2.z > 0.0)
        {
            blurred.w *= smoothstep(0.0, pc.color2.z, y - pc.color2.x);
        }
        if (pc.color2.w > 0.0)
        {
            blurred.w *= smoothstep(0.0, pc.color2.w, pc.color2.y - y);
        }
        uiBlurSurface.write(float4(blurred.xyz, fast::clamp(blurred.w * pc.effect0.w, 0.0, 1.0)), uint2(uint2(pixel)));
        return;
    }
    float2 p_1 = float2(pixel) + float2(0.5);
    float boundsPad = precise::max(shape_feather(pc), shape_softness(pc)) + primitive_bounds_padding(pc);
    bool temp_var_logical_10 = true;
    if (!(p_1.x < (pc.rect.x - boundsPad)))
    {
        temp_var_logical_10 = p_1.y < (pc.rect.y - boundsPad);
    }
    bool temp_var_logical_11 = true;
    if (!temp_var_logical_10)
    {
        temp_var_logical_11 = p_1.x > ((pc.rect.x + pc.rect.z) + boundsPad);
    }
    bool temp_var_logical_12 = true;
    if (!temp_var_logical_11)
    {
        temp_var_logical_12 = p_1.y > ((pc.rect.y + pc.rect.w) + boundsPad);
    }
    if (temp_var_logical_12)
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
        float2 param_var_pixel_8 = p_1;
        float3 lens = liquid_lens_shape(param_var_pixel_8, pc);
        float opticalScale = precise::max(pc.effect0.z, 0.5);
        float param_var_blurRadius = diffusionRadius;
        float clarity = glass_clarity(param_var_blurRadius);
        float shortSide = precise::min(lens.x, lens.y);
        bool paintedGlass = (pc.data.y & 524288u) != 0u;
        bool preserveColour = (pc.data.y & 268435456u) != 0u;
        bool compactLens = (pc.data.y & 134217728u) != 0u;
        bool temp_var_logical_13 = false;
        if (compactLens)
        {
            temp_var_logical_13 = (pc.data.y & 1024u) != 0u;
        }
        bool sliderLens = temp_var_logical_13;
        float temp_var_ternary_4;
        if (compactLens)
        {
            temp_var_ternary_4 = float((pc.data.z >> (21u & 31u)) & 255u) / 255.0;
        }
        else
        {
            temp_var_ternary_4 = 1.0;
        }
        float lensPresence = temp_var_ternary_4;
        float temp_var_ternary_5;
        if (compactLens)
        {
            temp_var_ternary_5 = (shortSide * 0.5) + 1.0;
        }
        else
        {
            float param_var_width = lens.x;
            float param_var_height = lens.y;
            float param_var_clarity = clarity;
            float param_var_scale = opticalScale;
            temp_var_ternary_5 = glass_edge_thickness(param_var_width, param_var_height, param_var_clarity, param_var_scale);
        }
        float edge = temp_var_ternary_5;
        float temp_var_ternary_6;
        if (paintedGlass)
        {
            float param_var_shortSide = shortSide;
            temp_var_ternary_6 = glass_rim_width(param_var_shortSide);
        }
        else
        {
            temp_var_ternary_6 = opticalScale;
        }
        float rimWidth = temp_var_ternary_6;
        float temp_var_ternary_7;
        if (paintedGlass)
        {
            temp_var_ternary_7 = 5.0;
        }
        else
        {
            temp_var_ternary_7 = 8.0;
        }
        float rimReach = temp_var_ternary_7;
        float2 normal = float2(0.0);
        float param_var_distance = _distance;
        float param_var_edge = edge;
        float param_var_width_1 = pc.rect.z;
        float param_var_height_1 = pc.rect.w;
        float param_var_normalX = 1.0;
        bool temp_var_logical_14 = true;
        if (!(glass_lens_band(param_var_distance, param_var_edge, param_var_width_1, param_var_height_1, param_var_normalX) > 0.0))
        {
            temp_var_logical_14 = _distance > ((-rimReach) * rimWidth);
        }
        if (temp_var_logical_14)
        {
            float2 param_var_pixel_9 = p_1 + float2(0.5, 0.0);
            float2 param_var_pixel_10 = p_1 - float2(0.5, 0.0);
            float2 param_var_pixel_11 = p_1 + float2(0.0, 0.5);
            float2 param_var_pixel_12 = p_1 - float2(0.0, 0.5);
            normal = float2(shape_sdf(param_var_pixel_9, pc) - shape_sdf(param_var_pixel_10, pc), shape_sdf(param_var_pixel_11, pc) - shape_sdf(param_var_pixel_12, pc));
            normal /= float2(precise::max(length(normal), 9.9999997473787516355514526367188e-05));
        }
        float param_var_distance_1 = _distance;
        float param_var_edge_1 = edge;
        float param_var_width_2 = pc.rect.z;
        float param_var_height_2 = pc.rect.w;
        float param_var_normalX_1 = normal.x;
        float band = glass_lens_band(param_var_distance_1, param_var_edge_1, param_var_width_2, param_var_height_2, param_var_normalX_1);
        float2 lensNormal = normal;
        uint primitive = pc.data.x & 255u;
        bool temp_var_logical_15 = false;
        if (!compactLens)
        {
            temp_var_logical_15 = band > 0.0;
        }
        bool temp_var_logical_16 = false;
        if (temp_var_logical_15)
        {
            bool temp_var_logical_17 = true;
            if (!(primitive == 1u))
            {
                temp_var_logical_17 = primitive == 2u;
            }
            bool temp_var_logical_18 = true;
            if (!temp_var_logical_17)
            {
                temp_var_logical_18 = primitive == 6u;
            }
            temp_var_logical_16 = temp_var_logical_18;
        }
        if (temp_var_logical_16)
        {
            float param_var_localX = p_1.x - pc.rect.x;
            float param_var_localY = p_1.y - pc.rect.y;
            float param_var_width_3 = pc.rect.z;
            float param_var_height_3 = pc.rect.w;
            float temp_var_ternary_8;
            if (primitive == 1u)
            {
                temp_var_ternary_8 = 0.0;
            }
            else
            {
                temp_var_ternary_8 = lens.z;
            }
            float param_var_radius_3 = temp_var_ternary_8;
            float param_var_contourX = normal.x;
            float param_var_contourY = normal.y;
            float normalX;
            float normalY;
            glass_corner_normal(param_var_localX, param_var_localY, param_var_width_3, param_var_height_3, param_var_radius_3, param_var_contourX, param_var_contourY, normalX, normalY);
            lensNormal = float2(normalX, normalY);
        }
        float strength = float(pc.data.z & 127u) / 127.0;
        float param_var_width_4 = lens.x;
        float param_var_height_4 = lens.y;
        float param_var_amount = strength;
        float param_var_clarity_1 = clarity;
        float param_var_scale_1 = opticalScale;
        float bend = glass_refraction_strength(param_var_width_4, param_var_height_4, param_var_amount, param_var_clarity_1, param_var_scale_1);
        if (paintedGlass)
        {
            bend *= 0.1500000059604644775390625;
        }
        float2 local = p_1 - pc.rect.xy;
        float lensPower = (lensPresence * strength) / 0.699999988079071044921875;
        float2 lensOffset;
        if (compactLens)
        {
            float temp_var_ternary_9;
            if (sliderLens)
            {
                float param_var_distance_2 = _distance;
                float param_var_shortSide_1 = shortSide;
                temp_var_ternary_9 = glass_knob_offset(param_var_distance_2, param_var_shortSide_1);
            }
            else
            {
                float param_var_distance_3 = _distance;
                float param_var_shortSide_2 = shortSide;
                float param_var_channel = 0.0;
                temp_var_ternary_9 = glass_magnifier_offset(param_var_distance_3, param_var_shortSide_2, param_var_channel);
            }
            lensOffset = (normal * lensPower) * temp_var_ternary_9;
        }
        else
        {
            float param_var_distance_4 = _distance;
            float param_var_edge_2 = edge;
            float param_var_strength = bend;
            float param_var_normalX_2 = lensNormal.x;
            float param_var_normalY = lensNormal.y;
            float param_var_localX_1 = local.x;
            float param_var_localY_1 = local.y;
            float param_var_width_5 = pc.rect.z;
            float param_var_height_5 = pc.rect.w;
            float offsetX;
            float offsetY;
            glass_lens_offset(param_var_distance_4, param_var_edge_2, param_var_strength, param_var_normalX_2, param_var_normalY, param_var_localX_1, param_var_localY_1, param_var_width_5, param_var_height_5, offsetX, offsetY);
            lensOffset = float2(offsetX, offsetY);
        }
        float2 samplePoint = float2(pixel) + lensOffset;
        float2 opticalNormal = lensNormal;
        float temp_var_ternary_10;
        if (compactLens)
        {
            float temp_var_ternary_11;
            if (sliderLens)
            {
                float param_var_distance_5 = _distance + 0.5;
                float param_var_shortSide_3 = shortSide;
                float param_var_distance_6 = _distance - 0.5;
                float param_var_shortSide_4 = shortSide;
                temp_var_ternary_11 = glass_knob_offset(param_var_distance_5, param_var_shortSide_3) - glass_knob_offset(param_var_distance_6, param_var_shortSide_4);
            }
            else
            {
                float param_var_distance_7 = _distance + 0.5;
                float param_var_shortSide_5 = shortSide;
                float param_var_channel_1 = 0.0;
                float param_var_distance_8 = _distance - 0.5;
                float param_var_shortSide_6 = shortSide;
                float param_var_channel_2 = 0.0;
                temp_var_ternary_11 = glass_magnifier_offset(param_var_distance_7, param_var_shortSide_5, param_var_channel_1) - glass_magnifier_offset(param_var_distance_8, param_var_shortSide_6, param_var_channel_2);
            }
            temp_var_ternary_10 = fast::clamp(abs(1.0 + (lensPower * temp_var_ternary_11)), 1.0, 8.0);
        }
        else
        {
            bool temp_var_logical_19 = false;
            if (!paintedGlass)
            {
                temp_var_logical_19 = bend > 0.0;
            }
            bool temp_var_logical_20 = false;
            if (temp_var_logical_19)
            {
                temp_var_logical_20 = band > 0.0;
            }
            float temp_var_ternary_12;
            if (temp_var_logical_20)
            {
                float param_var_distance_9 = _distance;
                float param_var_edge_3 = edge;
                float param_var_strength_1 = bend;
                float param_var_normalX_3 = lensNormal.x;
                float param_var_normalY_1 = lensNormal.y;
                float param_var_localX_2 = local.x;
                float param_var_localY_2 = local.y;
                float param_var_width_6 = pc.rect.z;
                float param_var_height_6 = pc.rect.w;
                temp_var_ternary_12 = glass_lens_footprint(param_var_distance_9, param_var_edge_3, param_var_strength_1, param_var_normalX_3, param_var_normalY_1, param_var_localX_2, param_var_localY_2, param_var_width_6, param_var_height_6);
            }
            else
            {
                temp_var_ternary_12 = 1.0;
            }
            temp_var_ternary_10 = temp_var_ternary_12;
        }
        float footprint = temp_var_ternary_10;
        bool temp_var_logical_21 = true;
        if (!compactLens)
        {
            temp_var_logical_21 = paintedGlass;
        }
        float temp_var_ternary_13;
        if (temp_var_logical_21)
        {
            float param_var_blurRadius_1 = diffusionRadius;
            float param_var_band = band;
            temp_var_ternary_13 = glass_rim_diffusion(param_var_blurRadius_1, param_var_band);
        }
        else
        {
            float param_var_blurRadius_2 = diffusionRadius;
            float param_var_band_1 = band;
            float param_var_shortSide_7 = shortSide;
            float param_var_scale_2 = opticalScale;
            temp_var_ternary_13 = glass_panel_diffusion(param_var_blurRadius_2, param_var_band_1, param_var_shortSide_7, param_var_scale_2);
        }
        float diffusion = temp_var_ternary_13;
        bool temp_var_logical_22 = true;
        if (!(strength > 0.0))
        {
            temp_var_logical_22 = diffusionRadius > 0.5;
        }
        bool opticalTone = temp_var_logical_22;
        bool temp_var_logical_23 = false;
        if (!paintedGlass)
        {
            temp_var_logical_23 = diffusion > 0.0;
        }
        float4 temp_var_ternary_14;
        if (temp_var_logical_23)
        {
            float2 param_var_samplePoint_1 = samplePoint;
            float param_var_radius_4 = radius;
            float2 param_var_axis_3 = float2(0.0, 1.0);
            bool param_var_readScratch_3 = true;
            temp_var_ternary_14 = liquid_diffuse(param_var_samplePoint_1, param_var_radius_4, param_var_axis_3, param_var_readScratch_3, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        else
        {
            temp_var_ternary_14 = float4(0.0);
        }
        float4 wide = temp_var_ternary_14;
        bool temp_var_logical_24 = false;
        if (!opticalTone)
        {
            temp_var_logical_24 = !paintedGlass;
        }
        float4 temp_var_ternary_15;
        if (temp_var_logical_24)
        {
            float2 param_var_coord = samplePoint;
            bool param_var_readScratch_4 = false;
            temp_var_ternary_15 = blur_input_color_at(param_var_coord, param_var_readScratch_4, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        else
        {
            float2 param_var_samplePoint_2 = samplePoint;
            float param_var_radius_5 = radius;
            float param_var_diffusion = diffusion;
            bool param_var_painted = paintedGlass;
            bool param_var_preserveColour = preserveColour;
            float2 param_var_normal = opticalNormal;
            float param_var_footprint = footprint;
            float4 param_var_wide = wide;
            temp_var_ternary_15 = liquid_backdrop(param_var_samplePoint_2, param_var_radius_5, param_var_diffusion, param_var_painted, param_var_preserveColour, param_var_normal, param_var_footprint, param_var_wide, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
        }
        source = temp_var_ternary_15;
        float spread = float((pc.data.z >> (7u & 31u)) & 127u) / 127.0;
        float temp_var_ternary_16;
        if (compactLens)
        {
            temp_var_ternary_16 = 0.0;
        }
        else
        {
            float param_var_amount_1 = spread;
            temp_var_ternary_16 = (glass_dispersion_strength(param_var_amount_1) * band) * (1.0 - (diffusion * 0.75));
        }
        float dispersion = temp_var_ternary_16;
        if (dispersion > 0.0)
        {
            float2 param_var_samplePoint_3 = samplePoint + (opticalNormal * dispersion);
            float param_var_radius_6 = radius;
            float param_var_diffusion_1 = diffusion;
            bool param_var_painted_1 = paintedGlass;
            bool param_var_preserveColour_1 = preserveColour;
            float2 param_var_normal_1 = opticalNormal;
            float param_var_footprint_1 = footprint;
            float4 param_var_wide_1 = wide;
            source.x = liquid_backdrop(param_var_samplePoint_3, param_var_radius_6, param_var_diffusion_1, param_var_painted_1, param_var_preserveColour_1, param_var_normal_1, param_var_footprint_1, param_var_wide_1, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).x;
            float2 param_var_samplePoint_4 = samplePoint - (opticalNormal * dispersion);
            float param_var_radius_7 = radius;
            float param_var_diffusion_2 = diffusion;
            bool param_var_painted_2 = paintedGlass;
            bool param_var_preserveColour_2 = preserveColour;
            float2 param_var_normal_2 = opticalNormal;
            float param_var_footprint_2 = footprint;
            float4 param_var_wide_2 = wide;
            source.z = liquid_backdrop(param_var_samplePoint_4, param_var_radius_7, param_var_diffusion_2, param_var_painted_2, param_var_preserveColour_2, param_var_normal_2, param_var_footprint_2, param_var_wide_2, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).z;
        }
        bool temp_var_logical_25 = false;
        if (compactLens)
        {
            temp_var_logical_25 = !sliderLens;
        }
        float temp_var_ternary_17;
        if (temp_var_logical_25)
        {
            float param_var_distance_10 = _distance;
            float param_var_shortSide_8 = shortSide;
            temp_var_ternary_17 = glass_magnifier_spread(param_var_distance_10, param_var_shortSide_8) * lensPower;
        }
        else
        {
            temp_var_ternary_17 = 0.0;
        }
        float magnifierSpread = temp_var_ternary_17;
        if (magnifierSpread > 0.0199999995529651641845703125)
        {
            float2 along = float2(-normal.y, -normal.x);
            float3 spectrum = source.xyz * float3(0.0, 0.3333333432674407958984375, 0.0);
            float temp_var_ternary_18;
            float temp_var_ternary_19;
            float temp_var_ternary_20;
            float temp_var_ternary_21;
            for (int tapIndex = 0; tapIndex < 6; tapIndex++)
            {
                float shift = (float(tapIndex) - 2.5) * 0.5;
                if (shift > 0.0)
                {
                    temp_var_ternary_18 = 0.25;
                }
                else
                {
                    temp_var_ternary_18 = -0.25;
                }
                shift += temp_var_ternary_18;
                float param_var_distance_11 = _distance;
                float param_var_shortSide_9 = shortSide;
                float param_var_channel_3 = shift * ((normal.y * normal.y) - (normal.x * normal.x));
                float2 tapPoint = (float2(pixel) + ((normal * lensPower) * glass_magnifier_offset(param_var_distance_11, param_var_shortSide_9, param_var_channel_3))) + ((along * shift) * magnifierSpread);
                float2 param_var_samplePoint_5 = tapPoint;
                float param_var_radius_8 = radius;
                float param_var_diffusion_3 = diffusion;
                bool param_var_painted_3 = paintedGlass;
                bool param_var_preserveColour_3 = preserveColour;
                float2 param_var_normal_3 = opticalNormal;
                float param_var_footprint_3 = footprint;
                float4 param_var_wide_3 = wide;
                float3 tap = liquid_backdrop(param_var_samplePoint_5, param_var_radius_8, param_var_diffusion_3, param_var_painted_3, param_var_preserveColour_3, param_var_normal_3, param_var_footprint_3, param_var_wide_3, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).xyz;
                if (shift > 0.25)
                {
                    temp_var_ternary_19 = 1.0;
                }
                else
                {
                    temp_var_ternary_19 = 0.0;
                }
                if (abs(shift) < 0.75)
                {
                    temp_var_ternary_20 = 1.0;
                }
                else
                {
                    temp_var_ternary_20 = 0.0;
                }
                if (shift < (-0.25))
                {
                    temp_var_ternary_21 = 1.0;
                }
                else
                {
                    temp_var_ternary_21 = 0.0;
                }
                spectrum += ((tap * float3(temp_var_ternary_19, temp_var_ternary_20, temp_var_ternary_21)) / float3(3.0));
            }
            source = float4(spectrum.x, spectrum.y, spectrum.z, source.w);
        }
        float rimStrength = float((pc.data.z >> (14u & 31u)) & 127u) / 127.0;
        bool temp_var_logical_26 = true;
        if (!compactLens)
        {
            temp_var_logical_26 = paintedGlass;
        }
        float temp_var_ternary_22;
        if (temp_var_logical_26)
        {
            temp_var_ternary_22 = 0.0;
        }
        else
        {
            float param_var_distance_12 = _distance;
            float param_var_rim = rimStrength;
            float param_var_clarity_2 = clarity;
            temp_var_ternary_22 = liquid_surround(param_var_distance_12, param_var_rim, param_var_clarity_2);
        }
        float surround = temp_var_ternary_22;
        if (surround > 0.0)
        {
            float4 nearby = float4(0.0);
            float2 tangent = float2(-normal.y, normal.x);
            float outward = precise::min(20.0, shortSide * 0.5);
            float temp_var_ternary_23;
            for (int tap_1 = 0; tap_1 < 6; tap_1++)
            {
                if (tap_1 < 3)
                {
                    temp_var_ternary_23 = 0.599999964237213134765625;
                }
                else
                {
                    temp_var_ternary_23 = 1.39999997615814208984375;
                }
                float2 param_var_coord_1 = (float2(pixel) + ((normal * outward) * temp_var_ternary_23)) + (((tangent * outward) * 0.60000002384185791015625) * float((tap_1 - 3 * (tap_1 / 3)) - 1));
                bool param_var_readScratch_5 = false;
                float4 value = blur_input_color_at(param_var_coord_1, param_var_readScratch_5, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
                nearby += float4(value.xyz * value.w, value.w);
            }
            float3 _1890 = mix(source.xyz, nearby.xyz / float3(precise::max(nearby.w, 9.9999997473787516355514526367188e-05)), float3((surround * nearby.w) / 6.0));
            source = float4(_1890.x, _1890.y, _1890.z, source.w);
        }
        bool temp_var_logical_27 = false;
        if (!paintedGlass)
        {
            temp_var_logical_27 = !preserveColour;
        }
        bool temp_var_logical_28 = false;
        if (temp_var_logical_27)
        {
            temp_var_logical_28 = opticalTone;
        }
        if (temp_var_logical_28)
        {
            float3 param_var_colour = source.xyz;
            float param_var_clarity_3 = clarity;
            float temp_var_ternary_24;
            if (compactLens)
            {
                temp_var_ternary_24 = 0.0;
            }
            else
            {
                float param_var_shortSide_10 = shortSide;
                float param_var_scale_3 = opticalScale;
                temp_var_ternary_24 = glass_panel_tone(param_var_shortSide_10, param_var_scale_3);
            }
            float param_var_panel = temp_var_ternary_24;
            float3 _1918 = liquid_tone(param_var_colour, param_var_clarity_3, param_var_panel);
            source = float4(_1918.x, _1918.y, _1918.z, source.w);
        }
        if (sliderLens)
        {
            float3 _1933 = mix(source.xyz, (source.xyz * 0.90600001811981201171875) + float3(0.09399999678134918212890625), float3(lensPresence));
            source = float4(_1933.x, _1933.y, _1933.z, source.w);
        }
        if (_distance > ((-rimReach) * rimWidth))
        {
            float phase = (float((pc.data.z >> (21u & 31u)) & 255u) / 255.0) * 6.283185482025146484375;
            float temp_var_ternary_25;
            if (compactLens)
            {
                float temp_var_ternary_26;
                if (sliderLens)
                {
                    temp_var_ternary_26 = 0.5499999523162841796875;
                }
                else
                {
                    temp_var_ternary_26 = 0.75;
                }
                temp_var_ternary_25 = lensPresence * temp_var_ternary_26;
            }
            else
            {
                float temp_var_ternary_27;
                if ((pc.data.y & 8192u) != 0u)
                {
                    temp_var_ternary_27 = 1.0;
                }
                else
                {
                    temp_var_ternary_27 = 0.699999988079071044921875 + (0.300000011920928955078125 * cos((phase + (((p_1.x - pc.rect.x) / precise::max(pc.rect.z, 1.0)) * 3.1415927410125732421875)) + (normal.y * 0.800000011920928955078125)));
                }
                temp_var_ternary_25 = temp_var_ternary_27;
            }
            float light = temp_var_ternary_25;
            float rim = float((pc.data.z >> (14u & 31u)) & 127u) / 127.0;
            float param_var_distance_13 = _distance;
            float param_var_width_7 = rimWidth;
            float param_var_normalX_4 = normal.x;
            float param_var_normalY_2 = normal.y;
            float param_var_strength_2 = rim;
            float param_var_light = light;
            bool param_var_painted_4 = paintedGlass;
            float highlight;
            float shade;
            glass_rim_response(param_var_distance_13, param_var_width_7, param_var_normalX_4, param_var_normalY_2, param_var_strength_2, param_var_light, param_var_painted_4, highlight, shade);
            if (compactLens)
            {
                float param_var_distance_14 = _distance;
                float param_var_width_8 = rimWidth;
                float param_var_normalX_5 = normal.x;
                float param_var_strength_3 = rim;
                float3 _2031 = precise::max(source.xyz - float3(glass_thumb_shade(param_var_distance_14, param_var_width_8, param_var_normalX_5, param_var_strength_3) * lensPresence), float3(0.0));
                source = float4(_2031.x, _2031.y, _2031.z, source.w);
            }
            else
            {
                float3 _2038 = source.xyz * (1.0 - shade);
                source = float4(_2038.x, _2038.y, _2038.z, source.w);
            }
            if (compactLens)
            {
                float3 param_var_colour_1 = float3(0.0);
                float param_var_amount_2 = highlight;
                float param_var_clarity_4 = clarity;
                float3 _2051 = source.xyz + liquid_highlight(param_var_colour_1, param_var_amount_2, param_var_clarity_4);
                source = float4(_2051.x, _2051.y, _2051.z, source.w);
            }
            else
            {
                if (!paintedGlass)
                {
                    float3 param_var_colour_2 = source.xyz;
                    float param_var_amount_3 = highlight;
                    float param_var_clarity_5 = clarity;
                    float3 _2063 = liquid_highlight(param_var_colour_2, param_var_amount_3, param_var_clarity_5);
                    source = float4(_2063.x, _2063.y, _2063.z, source.w);
                }
                else
                {
                    if (highlight > 0.001000000047497451305389404296875)
                    {
                        float reach = precise::min(shortSide * 1.60000002384185791015625, 120.0);
                        float spread_1 = precise::min(shortSide * 0.4000000059604644775390625, 24.0);
                        float2 tangent_1 = float2(-normal.y, normal.x);
                        float3 nearby_1 = float3(0.0);
                        float temp_var_ternary_28;
                        float temp_var_ternary_29;
                        for (int row = 0; row < 3; row++)
                        {
                            if (row == 1)
                            {
                                temp_var_ternary_28 = 0.5;
                            }
                            else
                            {
                                temp_var_ternary_28 = 0.25;
                            }
                            float radialWeight = temp_var_ternary_28;
                            float2 centre = float2(pixel) + ((normal * reach) * (0.1500000059604644775390625 + (0.3499999940395355224609375 * float(row))));
                            for (int column = 0; column < 3; column++)
                            {
                                if (column == 1)
                                {
                                    temp_var_ternary_29 = 0.5;
                                }
                                else
                                {
                                    temp_var_ternary_29 = 0.25;
                                }
                                float weight = radialWeight * temp_var_ternary_29;
                                float2 param_var_coord_2 = centre + ((tangent_1 * spread_1) * float(column - 1));
                                bool param_var_readScratch_6 = false;
                                nearby_1 += (blur_input_color_at(param_var_coord_2, param_var_readScratch_6, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc).xyz * weight);
                            }
                        }
                        float energy = precise::max(nearby_1.x, precise::max(nearby_1.y, nearby_1.z));
                        float3 rimColour = mix(float3(1.0), nearby_1 / float3(precise::max(energy, 9.9999997473787516355514526367188e-05)), float3(smoothstep(0.0, 0.180000007152557373046875, energy) * 0.949999988079071044921875)) * mix(0.85000002384185791015625, 1.0, smoothstep(0.0, 0.64999997615814208984375, energy));
                        if (paintedGlass)
                        {
                            rimColour = mix(rimColour, precise::min((source.xyz * 1.12000000476837158203125) + float3(0.07999999821186065673828125), float3(1.0)), float3(0.819999992847442626953125));
                        }
                        float chroma = precise::max(source.x, precise::max(source.y, source.z)) - precise::min(source.x, precise::min(source.y, source.z));
                        float temp_var_ternary_30;
                        if (paintedGlass)
                        {
                            temp_var_ternary_30 = smoothstep(0.64999997615814208984375, 0.87999999523162841796875, dot(source.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875))) * (1.0 - smoothstep(0.07999999821186065673828125, 0.180000007152557373046875, chroma));
                        }
                        else
                        {
                            temp_var_ternary_30 = 0.0;
                        }
                        float lightFinish = temp_var_ternary_30;
                        float temp_var_ternary_31;
                        if (paintedGlass)
                        {
                            temp_var_ternary_31 = mix(1.0, 1.17999994754791259765625, lightFinish);
                        }
                        else
                        {
                            temp_var_ternary_31 = 2.2000000476837158203125;
                        }
                        float reflectionWhite = temp_var_ternary_31;
                        float3 _2219 = source.xyz + ((precise::max(float3(reflectionWhite) - source.xyz, float3(0.0)) * rimColour) * highlight);
                        source = float4(_2219.x, _2219.y, _2219.z, source.w);
                    }
                }
            }
        }
    }
    else
    {
        int2 param_var_pixel_13 = pixel;
        uint param_var_passIndex_2 = passIndex;
        bool param_var_perpendicular_2 = true;
        float2 param_var_axis_4 = blur_axis(param_var_passIndex_2, param_var_perpendicular_2);
        float param_var_radius_9 = radius;
        bool param_var_readScratch_7 = true;
        source = sample_axis_blur(param_var_pixel_13, param_var_axis_4, param_var_radius_9, param_var_readScratch_7, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
    }
    float2 param_var_pixel_14 = p_1;
    float gradientAlpha = blur_gradient_alpha_factor(param_var_pixel_14, pc);
    if (pc.effect0.z > 0.5)
    {
        uiBlurSurface.write(source, uint2(uint2(pixel)));
        return;
    }
    float4 blurred_1 = float4(source.xyz, fast::clamp(((source.w * pc.effect0.w) * mask) * gradientAlpha, 0.0, 1.0));
    if (blurred_1.w <= 0.001000000047497451305389404296875)
    {
        return;
    }
    spvImageFence(uiBlurSurface);
    float4 dst_2 = uiBlurSurface.read(uint2(uint2(pixel)));
    float4 param_var_dst_2 = dst_2;
    float4 param_var_src_2 = blurred_1;
    uiBlurSurface.write(blend_over(param_var_dst_2, param_var_src_2), uint2(uint2(pixel)));
}

kernel void blur_2d_comp(constant type_ConstantBuffer_Renderer2DConstants& pc [[buffer(0)]], texture2d<float, access::read_write> sceneColorBuffer [[texture(0)]], texture2d<float> uiStaticSurface [[texture(1)]], texture2d<float> uiExternalBackdropSurface [[texture(2)]], texture2d<float, access::read_write> tempSurface [[texture(3)]], texture2d<float, access::read_write> uiBlurSurface [[texture(4)]], uint3 gl_NumWorkGroups [[threadgroups_per_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    spvUnsafeArray<float, 21> _278 = spvUnsafeArray<float, 21>({ -1.0, -0.89999997615814208984375, -0.800000011920928955078125, -0.699999988079071044921875, -0.60000002384185791015625, -0.5, -0.4000000059604644775390625, -0.300000011920928955078125, -0.20000000298023223876953125, -0.100000001490116119384765625, 0.0, 0.100000001490116119384765625, 0.20000000298023223876953125, 0.300000011920928955078125, 0.4000000059604644775390625, 0.5, 0.60000002384185791015625, 0.699999988079071044921875, 0.800000011920928955078125, 0.89999997615814208984375, 1.0 });
    spvUnsafeArray<float, 21> glassBlurOffsets = _278;
    spvUnsafeArray<float, 21> _279 = spvUnsafeArray<float, 21>({ 0.0199999995529651641845703125, 0.0390000008046627044677734375, 0.07400000095367431640625, 0.13500000536441802978515625, 0.236000001430511474609375, 0.3860000073909759521484375, 0.60699999332427978515625, 0.800000011920928955078125, 0.94599997997283935546875, 0.986000001430511474609375, 1.0, 0.986000001430511474609375, 0.94599997997283935546875, 0.800000011920928955078125, 0.60699999332427978515625, 0.3860000073909759521484375, 0.236000001430511474609375, 0.13500000536441802978515625, 0.07400000095367431640625, 0.0390000008046627044677734375, 0.0199999995529651641845703125 });
    spvUnsafeArray<float, 21> glassBlurWeights = _279;
    spvUnsafeArray<float, 41> _280 = spvUnsafeArray<float, 41>({ -1.0, -0.949999988079071044921875, -0.89999997615814208984375, -0.85000002384185791015625, -0.800000011920928955078125, -0.75, -0.699999988079071044921875, -0.64999997615814208984375, -0.60000002384185791015625, -0.550000011920928955078125, -0.5, -0.449999988079071044921875, -0.4000000059604644775390625, -0.3499999940395355224609375, -0.300000011920928955078125, -0.25, -0.20000000298023223876953125, -0.1500000059604644775390625, -0.100000001490116119384765625, -0.0500000007450580596923828125, 0.0, 0.0500000007450580596923828125, 0.100000001490116119384765625, 0.1500000059604644775390625, 0.20000000298023223876953125, 0.25, 0.300000011920928955078125, 0.3499999940395355224609375, 0.4000000059604644775390625, 0.449999988079071044921875, 0.5, 0.550000011920928955078125, 0.60000002384185791015625, 0.64999997615814208984375, 0.699999988079071044921875, 0.75, 0.800000011920928955078125, 0.85000002384185791015625, 0.89999997615814208984375, 0.949999988079071044921875, 1.0 });
    spvUnsafeArray<float, 41> glassForegroundBlurOffsets = _280;
    spvUnsafeArray<float, 41> _281 = spvUnsafeArray<float, 41>({ 0.017999999225139617919921875, 0.02700000070035457611083984375, 0.0390000008046627044677734375, 0.056000001728534698486328125, 0.076999999582767486572265625, 0.104999996721744537353515625, 0.1410000026226043701171875, 0.185000002384185791015625, 0.23700000345706939697265625, 0.2980000078678131103515625, 0.3680000007152557373046875, 0.444999992847442626953125, 0.527000010013580322265625, 0.612999975681304931640625, 0.698000013828277587890625, 0.778999984264373779296875, 0.8519999980926513671875, 0.913999974727630615234375, 0.961000025272369384765625, 0.9900000095367431640625, 1.0, 0.9900000095367431640625, 0.961000025272369384765625, 0.913999974727630615234375, 0.8519999980926513671875, 0.778999984264373779296875, 0.698000013828277587890625, 0.612999975681304931640625, 0.527000010013580322265625, 0.444999992847442626953125, 0.3680000007152557373046875, 0.2980000078678131103515625, 0.23700000345706939697265625, 0.185000002384185791015625, 0.1410000026226043701171875, 0.104999996721744537353515625, 0.076999999582767486572265625, 0.056000001728534698486328125, 0.0390000008046627044677734375, 0.02700000070035457611083984375, 0.017999999225139617919921875 });
    spvUnsafeArray<float, 41> glassForegroundBlurWeights = _281;
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, gl_NumWorkGroups, glassBlurOffsets, glassBlurWeights, glassForegroundBlurOffsets, glassForegroundBlurWeights, sceneColorBuffer, tempSurface, uiBlurSurface, uiStaticSurface, uiExternalBackdropSurface, pc);
}
