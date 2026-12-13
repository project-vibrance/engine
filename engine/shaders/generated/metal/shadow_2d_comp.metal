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
uint vibrance_primitive_type(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    return pc.data.x & 255u;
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
float primitive_bounds_padding(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (vibrance_primitive_type(pc) != 7u)
    {
        return 0.0;
    }
    float2 param_var_size = precise::max(pc.rect.zw, float2(1.0));
    float param_var_amount = pc.effect1.z;
    float param_var_depth = pc.effect1.w;
    return notch_flare_size(param_var_size, param_var_amount, param_var_depth) + 6.0;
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
float4 unpack_corner_radii(thread const uint& _packed)
{
    return float4(float(_packed & 255u), float((_packed >> (8u & 31u)) & 255u), float((_packed >> (16u & 31u)) & 255u), float((_packed >> (24u & 31u)) & 255u));
}

static inline __attribute__((always_inline))
float positive_modulo(thread const float& value, thread const float& period)
{
    return value - (period * floor(value / period));
}

static inline __attribute__((always_inline))
float positive_angle(thread const float& angle)
{
    float param_var_value = angle;
    float param_var_period = 6.283185482025146484375;
    float param_var_value_1 = positive_modulo(param_var_value, param_var_period) + 6.283185482025146484375;
    float param_var_period_1 = 6.283185482025146484375;
    return positive_modulo(param_var_value_1, param_var_period_1);
}

static inline __attribute__((always_inline))
float sd_circular_progress(thread const float2& pixel, thread const float4& rect, thread const float4& arcParams)
{
    float progress = fast::clamp(arcParams.x, 0.0, 1.0);
    if (progress <= 9.9999997473787516355514526367188e-06)
    {
        return 1000000.0;
    }
    float2 halfSize = precise::max(rect.zw * 0.5, float2(0.5));
    float2 p = pixel - (rect.xy + halfSize);
    float outerRadius = precise::max(precise::min(halfSize.x, halfSize.y), 0.5);
    float halfStroke = fast::clamp(arcParams.y * 0.5, 0.0, outerRadius);
    float centerRadius = precise::max(outerRadius - halfStroke, 0.0);
    float ringSdf = abs(length(p) - centerRadius) - halfStroke;
    if (progress >= 0.999989986419677734375)
    {
        return ringSdf;
    }
    float angle = precise::atan2(p.y, p.x);
    float temp_var_ternary;
    if (arcParams.w >= 0.0)
    {
        float param_var_angle = angle - arcParams.z;
        temp_var_ternary = positive_angle(param_var_angle);
    }
    else
    {
        float param_var_angle_1 = arcParams.z - angle;
        temp_var_ternary = positive_angle(param_var_angle_1);
    }
    float relativeAngle = temp_var_ternary;
    float sweep = 6.283185482025146484375 * progress;
    if (relativeAngle <= sweep)
    {
        return ringSdf;
    }
    float temp_var_ternary_1;
    if (arcParams.w >= 0.0)
    {
        temp_var_ternary_1 = 1.0;
    }
    else
    {
        temp_var_ternary_1 = -1.0;
    }
    float direction = temp_var_ternary_1;
    float2 startPoint = float2(cos(arcParams.z), sin(arcParams.z)) * centerRadius;
    float endAngle = arcParams.z + (direction * sweep);
    float2 endPoint = float2(cos(endAngle), sin(endAngle)) * centerRadius;
    return precise::min(length(p - startPoint), length(p - endPoint)) - halfStroke;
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
        float2 p = pixel - center;
        float2 param_var_p = p;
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
float sd_rounded_box(thread const float2& p, thread const float2& halfSize, thread const float& radius)
{
    float2 q = abs(p) - precise::max(halfSize - float2(radius), float2(0.0));
    return (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
}

static inline __attribute__((always_inline))
float sd_rounded_box_corners(thread const float2& p, thread const float2& halfSize, thread const float4& radii)
{
    float2 param_var_p = p;
    float4 param_var_radii = radii;
    float radius = fast::clamp(corner_radius_for(param_var_p, param_var_radii), 0.0, precise::min(halfSize.x, halfSize.y));
    float2 param_var_p_1 = p;
    float2 param_var_halfSize = halfSize;
    float param_var_radius = radius;
    return sd_rounded_box(param_var_p_1, param_var_halfSize, param_var_radius);
}

static inline __attribute__((always_inline))
float shadow_sdf_for(thread const float2& pixel, thread const float4& rect, thread const float& cornerRadius, thread const float4& cornerRadii, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 halfSize = precise::max(rect.zw * 0.5, float2(0.5));
    float2 center = rect.xy + halfSize;
    float2 p = pixel - center;
    if (vibrance_primitive_type(pc) == 8u)
    {
        float2 param_var_pixel = pixel;
        float4 param_var_rect = rect;
        float4 param_var_arcParams = pc.uvRect;
        return sd_circular_progress(param_var_pixel, param_var_rect, param_var_arcParams);
    }
    if (vibrance_primitive_type(pc) == 3u)
    {
        float2 q = p / halfSize;
        return (length(q) - 1.0) * precise::min(halfSize.x, halfSize.y);
    }
    float temp_var_ternary;
    if (vibrance_primitive_type(pc) == 1u)
    {
        temp_var_ternary = 0.0;
    }
    else
    {
        temp_var_ternary = fast::clamp(cornerRadius, 0.0, precise::min(halfSize.x, halfSize.y));
    }
    float radius = temp_var_ternary;
    float squircleAmount = fast::clamp(pc.effect1.x, 0.0, 1.0);
    float temp_var_ternary_1;
    if (pc.effect1.y <= 0.001000000047497451305389404296875)
    {
        temp_var_ternary_1 = 4.0;
    }
    else
    {
        temp_var_ternary_1 = pc.effect1.y;
    }
    float squirclePower = fast::clamp(temp_var_ternary_1, 2.0, 5.0);
    if (vibrance_primitive_type(pc) == 6u)
    {
        float2 param_var_p = p;
        float2 param_var_halfSize = halfSize;
        float param_var_radius = radius;
        float param_var_amount = squircleAmount;
        float param_var_power = squirclePower;
        return sd_squircle_box(param_var_p, param_var_halfSize, param_var_radius, param_var_amount, param_var_power);
    }
    if (vibrance_primitive_type(pc) == 7u)
    {
        float2 param_var_pixel_1 = pixel;
        float4 param_var_rect_1 = rect;
        float param_var_cornerRadius = radius;
        float param_var_squircleAmount = squircleAmount;
        float param_var_squirclePower = squirclePower;
        float param_var_notchAmount = pc.effect1.z;
        float param_var_notchDepthOverride = pc.effect1.w;
        return sd_notched_squircle(param_var_pixel_1, param_var_rect_1, param_var_cornerRadius, param_var_squircleAmount, param_var_squirclePower, param_var_notchAmount, param_var_notchDepthOverride);
    }
    bool temp_var_logical = false;
    if (vibrance_primitive_type(pc) != 1u)
    {
        temp_var_logical = (pc.data.y & 65536u) != 0u;
    }
    if (temp_var_logical)
    {
        float2 param_var_p_1 = p;
        float2 param_var_halfSize_1 = halfSize;
        float4 param_var_radii = cornerRadii;
        return sd_rounded_box_corners(param_var_p_1, param_var_halfSize_1, param_var_radii);
    }
    float2 param_var_p_2 = p;
    float2 param_var_halfSize_2 = halfSize;
    float param_var_radius_1 = radius;
    return sd_rounded_box(param_var_p_2, param_var_halfSize_2, param_var_radius_1);
}

static inline __attribute__((always_inline))
float shadow_sdf(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool temp_var_logical = false;
    if ((pc.data.y & 16777216u) != 0u)
    {
        temp_var_logical = vibrance_primitive_type(pc) == 7u;
    }
    if (temp_var_logical)
    {
        float2 halfSize = precise::max(pc.rect.zw * 0.5, float2(0.5));
        float2 p = pixel - (pc.rect.xy + halfSize);
        float radius = fast::clamp(pc.effect0.x, 0.0, precise::min(halfSize.x, halfSize.y));
        float2 param_var_p = p;
        float2 param_var_halfSize = halfSize;
        float param_var_radius = radius;
        float param_var_amount = fast::clamp(pc.effect1.x, 0.0, 1.0);
        float temp_var_ternary;
        if (pc.effect1.y <= 0.001000000047497451305389404296875)
        {
            temp_var_ternary = 4.0;
        }
        else
        {
            temp_var_ternary = pc.effect1.y;
        }
        float param_var_power = fast::clamp(temp_var_ternary, 2.0, 5.0);
        return sd_squircle_box(param_var_p, param_var_halfSize, param_var_radius, param_var_amount, param_var_power);
    }
    float2 param_var_pixel = pixel;
    float4 param_var_rect = pc.rect;
    float param_var_cornerRadius = pc.effect0.x;
    uint param_var_packed = pc.data.z;
    float4 param_var_cornerRadii = unpack_corner_radii(param_var_packed);
    return shadow_sdf_for(param_var_pixel, param_var_rect, param_var_cornerRadius, param_var_cornerRadii, pc);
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
void src_main(thread const uint3& dispatchThread, thread uint3& gl_NumWorkGroups, texture2d<float, access::read_write> colorBuffer, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint tail = pc.data.x >> (8u & 31u);
    uint2 exactExtent = (gl_NumWorkGroups.xy * uint2(8u)) - uint2(tail & 7u, (tail >> (3u & 31u)) & 7u);
    if (any(dispatchThread.xy >= exactExtent))
    {
        return;
    }
    int2 pixel = dispatch_origin(pc) + int2(dispatchThread.xy);
    uint2 _150 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _150.x;
    screenSizeDimensions.y = _150.y;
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
    float blurRadius = precise::max(pc.effect0.y, 0.5);
    float boundsPad = blurRadius + primitive_bounds_padding(pc);
    bool temp_var_logical_3 = true;
    if (!(p.x < (pc.rect.x - boundsPad)))
    {
        temp_var_logical_3 = p.y < (pc.rect.y - boundsPad);
    }
    bool temp_var_logical_4 = true;
    if (!temp_var_logical_3)
    {
        temp_var_logical_4 = p.x > ((pc.rect.x + pc.rect.z) + boundsPad);
    }
    bool temp_var_logical_5 = true;
    if (!temp_var_logical_4)
    {
        temp_var_logical_5 = p.y > ((pc.rect.y + pc.rect.w) + boundsPad);
    }
    if (temp_var_logical_5)
    {
        return;
    }
    float2 param_var_pixel = p;
    float sdf = shadow_sdf(param_var_pixel, pc);
    float alpha = ((1.0 - smoothstep(-blurRadius, blurRadius, sdf)) * pc.color0.w) * pc.effect0.w;
    if ((pc.data.y & 8388608u) != 0u)
    {
        float sourceCornerRadius = precise::max(pc.effect0.x - pc.effect0.z, 0.0);
        float2 param_var_pixel_1 = p;
        float4 param_var_rect = pc.color1;
        float param_var_cornerRadius = sourceCornerRadius;
        float4 param_var_cornerRadii = pc.color2;
        float sourceSdf = shadow_sdf_for(param_var_pixel_1, param_var_rect, param_var_cornerRadius, param_var_cornerRadii, pc);
        float clipFeather = fast::clamp(blurRadius * 0.07999999821186065673828125, 0.75, 2.0);
        alpha *= smoothstep(-clipFeather, clipFeather, sourceSdf);
    }
    if (alpha <= 0.001000000047497451305389404296875)
    {
        return;
    }
    float4 shadow = float4(pc.color0.xyz, alpha);
    spvImageFence(colorBuffer);
    float4 dst = colorBuffer.read(uint2(uint2(pixel)));
    float4 param_var_dst = dst;
    float4 param_var_src = shadow;
    colorBuffer.write(blend_over(param_var_dst, param_var_src), uint2(uint2(pixel)));
}

kernel void shadow_2d_comp(constant type_ConstantBuffer_Renderer2DConstants& pc [[buffer(0)]], texture2d<float, access::read_write> colorBuffer [[texture(0)]], uint3 gl_NumWorkGroups [[threadgroups_per_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, gl_NumWorkGroups, colorBuffer, pc);
}
