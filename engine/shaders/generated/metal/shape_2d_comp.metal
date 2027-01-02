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

struct SurfacePoint
{
    short inside;
    float2 uv;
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
float4 own_shape_parameters(constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 2147483648u) != 0u)
    {
        return pc.color2;
    }
    bool reserved = (pc.data.y & (4096u | 32768u)) != 0u;
    float4 temp_var_ternary;
    if (reserved)
    {
        temp_var_ternary = float4(1.0, 4.0, 0.0, 0.0);
    }
    else
    {
        temp_var_ternary = pc.effect1;
    }
    return temp_var_ternary;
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
float primitive_bounds_padding(thread const float4& shapeParams, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (vibrance_primitive_type(pc) != 7u)
    {
        return 0.0;
    }
    float2 param_var_size = precise::max(pc.rect.zw, float2(1.0));
    float param_var_amount = shapeParams.z;
    float param_var_depth = shapeParams.w;
    return notch_flare_size(param_var_size, param_var_amount, param_var_depth) + 6.0;
}

static inline __attribute__((always_inline))
bool constant_solid_interior(thread const float2& pixelCenter, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint varyingStyles = 570497057u;
    bool temp_var_logical = true;
    if (!((pc.data.y & varyingStyles) != 0u))
    {
        bool temp_var_logical_1 = false;
        if (vibrance_primitive_type(pc) != 1u)
        {
            temp_var_logical_1 = vibrance_primitive_type(pc) != 2u;
        }
        bool temp_var_logical_2 = false;
        if (temp_var_logical_1)
        {
            temp_var_logical_2 = vibrance_primitive_type(pc) != 6u;
        }
        temp_var_logical = temp_var_logical_2;
    }
    if (temp_var_logical)
    {
        return false;
    }
    float2 halfSize = precise::max(pc.rect.zw * 0.5, float2(0.5));
    float temp_var_ternary;
    if (vibrance_primitive_type(pc) == 1u)
    {
        temp_var_ternary = 0.0;
    }
    else
    {
        temp_var_ternary = fast::clamp(pc.effect0.x, 0.0, precise::min(halfSize.x, halfSize.y));
    }
    float radius = temp_var_ternary;
    float softness = precise::max(pc.effect0.z, 0.5);
    float temp_var_ternary_1;
    if ((pc.data.y & 8192u) != 0u)
    {
        temp_var_ternary_1 = 7.5;
    }
    else
    {
        temp_var_ternary_1 = 0.0;
    }
    float rimInset = temp_var_ternary_1;
    float inset = ((radius + precise::max(precise::max(pc.effect0.y, 0.0), rimInset)) + softness) + 0.5;
    float2 distanceFromCentre = abs(pixelCenter - (pc.rect.xy + halfSize));
    if (any(distanceFromCentre >= (halfSize - float2(inset))))
    {
        return false;
    }
    if ((pc.data.y & 32768u) != 0u)
    {
        uint maskPrimitive = (pc.data.z >> (8u & 31u)) & 15u;
        bool temp_var_logical_3 = false;
        if (maskPrimitive != 1u)
        {
            temp_var_logical_3 = maskPrimitive != 2u;
        }
        bool temp_var_logical_4 = false;
        if (temp_var_logical_3)
        {
            temp_var_logical_4 = maskPrimitive != 6u;
        }
        if (temp_var_logical_4)
        {
            return false;
        }
        float2 maskHalfSize = precise::max(pc.effect1.zw * 0.5, float2(0.5));
        float temp_var_ternary_2;
        if (maskPrimitive == 1u)
        {
            temp_var_ternary_2 = 0.0;
        }
        else
        {
            temp_var_ternary_2 = fast::clamp(float(pc.data.z & 255u), 0.0, precise::min(maskHalfSize.x, maskHalfSize.y));
        }
        float maskRadius = temp_var_ternary_2;
        float maskInset = (maskRadius + precise::max(softness, 0.75)) + 0.5;
        float2 maskDistance = abs(pixelCenter - (pc.effect1.xy + maskHalfSize));
        if (any(maskDistance >= (maskHalfSize - float2(maskInset))))
        {
            return false;
        }
    }
    return true;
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
float circular_progress_relative_angle(thread const float2& p, thread const float4& arcParams)
{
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
    return temp_var_ternary;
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
    float sweep = 6.283185482025146484375 * progress;
    float2 param_var_p = p;
    float4 param_var_arcParams = arcParams;
    float relativeAngle = circular_progress_relative_angle(param_var_p, param_var_arcParams);
    if (relativeAngle <= sweep)
    {
        return ringSdf;
    }
    float temp_var_ternary;
    if (arcParams.w >= 0.0)
    {
        temp_var_ternary = 1.0;
    }
    else
    {
        temp_var_ternary = -1.0;
    }
    float direction = temp_var_ternary;
    float2 startPoint = float2(cos(arcParams.z), sin(arcParams.z)) * centerRadius;
    float endAngle = arcParams.z + (direction * sweep);
    float2 endPoint = float2(cos(endAngle), sin(endAngle)) * centerRadius;
    return precise::min(length(p - startPoint), length(p - endPoint)) - halfStroke;
}

static inline __attribute__((always_inline))
float4 unpack_corner_radii(thread const uint& _packed)
{
    return float4(float(_packed & 255u), float((_packed >> (8u & 31u)) & 255u), float((_packed >> (16u & 31u)) & 255u), float((_packed >> (24u & 31u)) & 255u));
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
float sd_liquid_bridge(thread const float2& p, thread const float2& halfSize, thread const float& amount)
{
    float radius = precise::max(halfSize.y, 0.5);
    float centerOffset = precise::max(halfSize.x - radius, 0.0);
    float2 source = p - float2(-centerOffset, 0.0);
    float left = length(source) - radius;
    float right = length(p - float2(centerOffset, 0.0)) - radius;
    float centerDistance = centerOffset * 2.0;
    float surfaceGap = precise::max(centerDistance - (radius * 2.0), 0.0);
    float easedAmount = smoothstep(0.0, 1.0, fast::clamp(amount, 0.0, 1.0));
    float separationFactor = smoothstep(0.0, radius * 0.89999997615814208984375, centerDistance);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.89999997615814208984375, surfaceGap);
    float neckBand = 1.0 - smoothstep(radius * 0.64999997615814208984375, radius, abs(p.y));
    float smoothing = ((((radius * 1.60000002384185791015625) * easedAmount) * separationFactor) * proximity) * neckBand;
    if (smoothing <= 0.001000000047497451305389404296875)
    {
        return precise::min(left, right);
    }
    float blend = fast::clamp(0.5 + ((0.5 * (right - left)) / smoothing), 0.0, 1.0);
    return mix(right, left, blend) - ((smoothing * blend) * (1.0 - blend));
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
    LiquidUnionFields _3475 = liquid_union_fields(param_var_pixel, param_var_bounds, param_var_first, param_var_second);
    LiquidUnionFields fields = _3475;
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
float primitive_sdf(thread const float2& pixel, thread const float4& rect, thread const uint& primitive, thread const float& cornerRadius, thread const float4& cornerRadii, thread const bool& useCornerRadii, thread const float4& shapeParams, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 halfSize = precise::max(rect.zw * 0.5, float2(0.5));
    float2 center = rect.xy + halfSize;
    float2 p = pixel - center;
    if (primitive == 3u)
    {
        float2 q = p / halfSize;
        return (length(q) - 1.0) * precise::min(halfSize.x, halfSize.y);
    }
    float temp_var_ternary;
    if (primitive == 1u)
    {
        temp_var_ternary = 0.0;
    }
    else
    {
        temp_var_ternary = fast::clamp(cornerRadius, 0.0, precise::min(halfSize.x, halfSize.y));
    }
    float radius = temp_var_ternary;
    float squircleAmount = fast::clamp(shapeParams.x, 0.0, 1.0);
    float temp_var_ternary_1;
    if (shapeParams.y <= 0.001000000047497451305389404296875)
    {
        temp_var_ternary_1 = 4.0;
    }
    else
    {
        temp_var_ternary_1 = shapeParams.y;
    }
    float squirclePower = fast::clamp(temp_var_ternary_1, 2.0, 5.0);
    if (primitive == 6u)
    {
        float temp_var_ternary_2;
        if (useCornerRadii)
        {
            float2 param_var_p = p;
            float2 param_var_halfSize = halfSize;
            float4 param_var_radii = cornerRadii;
            float param_var_amount = squircleAmount;
            float param_var_power = squirclePower;
            temp_var_ternary_2 = sd_squircle_box_corners(param_var_p, param_var_halfSize, param_var_radii, param_var_amount, param_var_power);
        }
        else
        {
            float2 param_var_p_1 = p;
            float2 param_var_halfSize_1 = halfSize;
            float param_var_radius = radius;
            float param_var_amount_1 = squircleAmount;
            float param_var_power_1 = squirclePower;
            temp_var_ternary_2 = sd_squircle_box(param_var_p_1, param_var_halfSize_1, param_var_radius, param_var_amount_1, param_var_power_1);
        }
        return temp_var_ternary_2;
    }
    if (primitive == 7u)
    {
        float2 param_var_pixel = pixel;
        float4 param_var_rect = rect;
        float param_var_cornerRadius = radius;
        float param_var_squircleAmount = squircleAmount;
        float param_var_squirclePower = squirclePower;
        float param_var_notchAmount = shapeParams.z;
        float param_var_notchDepthOverride = shapeParams.w;
        return sd_notched_squircle(param_var_pixel, param_var_rect, param_var_cornerRadius, param_var_squircleAmount, param_var_squirclePower, param_var_notchAmount, param_var_notchDepthOverride);
    }
    if (primitive == 9u)
    {
        float2 param_var_p_2 = p;
        float2 param_var_halfSize_2 = halfSize;
        float param_var_amount_2 = pc.uvRect.x;
        return sd_liquid_bridge(param_var_p_2, param_var_halfSize_2, param_var_amount_2);
    }
    if (primitive == 11u)
    {
        float2 param_var_pixel_1 = pixel;
        float4 param_var_bounds = rect;
        float4 param_var_first = pc.uvRect;
        float4 param_var_second = pc.color2;
        return sd_liquid_union(param_var_pixel_1, param_var_bounds, param_var_first, param_var_second);
    }
    bool temp_var_logical = false;
    if (primitive != 1u)
    {
        temp_var_logical = useCornerRadii;
    }
    if (temp_var_logical)
    {
        float2 param_var_p_3 = p;
        float2 param_var_halfSize_3 = halfSize;
        float4 param_var_radii_1 = cornerRadii;
        return sd_rounded_box_corners(param_var_p_3, param_var_halfSize_3, param_var_radii_1);
    }
    float2 param_var_p_4 = p;
    float2 param_var_halfSize_4 = halfSize;
    float param_var_radius_1 = radius;
    return sd_rounded_box(param_var_p_4, param_var_halfSize_4, param_var_radius_1);
}

static inline __attribute__((always_inline))
float shape_sdf(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if (vibrance_primitive_type(pc) == 8u)
    {
        float2 param_var_pixel = pixel;
        float4 param_var_rect = pc.rect;
        float4 param_var_arcParams = pc.uvRect;
        return sd_circular_progress(param_var_pixel, param_var_rect, param_var_arcParams);
    }
    bool useCornerRadii = (pc.data.y & 65536u) != 0u;
    float4 temp_var_ternary;
    if (useCornerRadii)
    {
        uint param_var_packed = pc.data.z;
        temp_var_ternary = unpack_corner_radii(param_var_packed);
    }
    else
    {
        temp_var_ternary = float4(pc.effect0.x);
    }
    float4 cornerRadii = temp_var_ternary;
    bool temp_var_logical = false;
    if (useCornerRadii)
    {
        temp_var_logical = (pc.data.y & 2147483648u) != 0u;
    }
    if (temp_var_logical)
    {
        uint corners = (pc.data.z >> (20u & 31u)) & 15u;
        cornerRadii = float4(float(corners & 1u), float((corners >> (1u & 31u)) & 1u), float((corners >> (2u & 31u)) & 1u), float((corners >> (3u & 31u)) & 1u)) * pc.effect0.x;
    }
    bool effect1Reserved = (pc.data.y & (4096u | 32768u)) != 0u;
    float4 shapeParams = own_shape_parameters(pc);
    float2 param_var_pixel_1 = pixel;
    float4 param_var_rect_1 = pc.rect;
    uint param_var_primitive = vibrance_primitive_type(pc);
    float param_var_cornerRadius = pc.effect0.x;
    float4 param_var_cornerRadii = cornerRadii;
    bool param_var_useCornerRadii = useCornerRadii;
    float4 param_var_shapeParams = shapeParams;
    return primitive_sdf(param_var_pixel_1, param_var_rect_1, param_var_primitive, param_var_cornerRadius, param_var_cornerRadii, param_var_useCornerRadii, param_var_shapeParams, pc);
}

static inline __attribute__((always_inline))
float shape_mask_alpha(thread const float2& pixel, thread const float& softness, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 32768u) == 0u)
    {
        return 1.0;
    }
    uint primitive = (pc.data.z >> (8u & 31u)) & 15u;
    float radius = float(pc.data.z & 255u);
    float squircleAmount = float((pc.data.z >> (12u & 31u)) & 15u) / 15.0;
    float squirclePower = 2.0 + ((float((pc.data.z >> (16u & 31u)) & 15u) / 15.0) * 3.0);
    float notchAmount = float((pc.data.z >> (20u & 31u)) & 15u) / 15.0;
    float notchDepth = float((pc.data.z >> (24u & 31u)) & 255u);
    float4 maskParams = float4(squircleAmount, squirclePower, notchAmount, notchDepth);
    float2 param_var_pixel = pixel;
    float4 param_var_rect = pc.effect1;
    uint param_var_primitive = primitive;
    float param_var_cornerRadius = radius;
    float4 param_var_cornerRadii = float4(radius);
    bool param_var_useCornerRadii = false;
    float4 param_var_shapeParams = maskParams;
    float sdf = primitive_sdf(param_var_pixel, param_var_rect, param_var_primitive, param_var_cornerRadius, param_var_cornerRadii, param_var_useCornerRadii, param_var_shapeParams, pc);
    float inwardSoftness = precise::max(softness, 0.75);
    if ((pc.data.y & 536870912u) != 0u)
    {
        return smoothstep(0.0, inwardSoftness, sdf);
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
    return 1.0 - smoothstep(-inwardSoftness, 0.0, sdf);
}

static inline __attribute__((always_inline))
float top_outline_factor_for_notch(thread const float2& pixel, thread const float& outlineWidth, thread const float& softness, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    bool effect1Reserved = (pc.data.y & (4096u | 32768u)) != 0u;
    float4 params = own_shape_parameters(pc);
    bool temp_var_logical = false;
    if (effect1Reserved)
    {
        temp_var_logical = (pc.data.y & 2147483648u) == 0u;
    }
    bool temp_var_logical_1 = true;
    if (!temp_var_logical)
    {
        temp_var_logical_1 = vibrance_primitive_type(pc) != 7u;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = params.z <= 0.00999999977648258209228515625;
    }
    bool temp_var_logical_3 = true;
    if (!temp_var_logical_2)
    {
        temp_var_logical_3 = outlineWidth <= 0.001000000047497451305389404296875;
    }
    if (temp_var_logical_3)
    {
        return 1.0;
    }
    float notchSuppression = smoothstep(0.039999999105930328369140625, 0.2199999988079071044921875, fast::clamp(params.z, 0.0, 1.0));
    float topDistance = pixel.y - pc.rect.y;
    float topEdgeFactor = smoothstep(outlineWidth + (softness * 0.25), outlineWidth + (softness * 1.75), topDistance);
    return mix(1.0, topEdgeFactor, notchSuppression);
}

static inline __attribute__((always_inline))
float liquid_union_gradient(thread const float& y, thread const float4& first, thread const float4& second)
{
    float temp_var_ternary;
    if (first.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary = first.y;
    }
    else
    {
        temp_var_ternary = second.y;
    }
    float start = temp_var_ternary;
    float temp_var_ternary_1;
    if (first.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary_1 = first.y + first.w;
    }
    else
    {
        temp_var_ternary_1 = second.y + second.w;
    }
    float end = temp_var_ternary_1;
    if (second.w > 0.001000000047497451305389404296875)
    {
        start = precise::min(start, second.y);
        end = precise::max(end, second.y + second.w);
    }
    return fast::clamp((y - start) / precise::max(end - start, 0.001000000047497451305389404296875), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float circular_progress_gradient_t(thread const float2& pixel, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 halfSize = precise::max(pc.rect.zw * 0.5, float2(0.5));
    float2 p = pixel - (pc.rect.xy + halfSize);
    float progress = fast::clamp(pc.uvRect.x, 0.0, 1.0);
    float sweep = precise::max(6.283185482025146484375 * progress, 9.9999997473787516355514526367188e-06);
    float2 param_var_p = p;
    float4 param_var_arcParams = pc.uvRect;
    float relativeAngle = circular_progress_relative_angle(param_var_p, param_var_arcParams);
    if (progress >= 0.999989986419677734375)
    {
        float loopT = fast::clamp(relativeAngle / 6.283185482025146484375, 0.0, 1.0);
        return 0.5 - (0.5 * cos(6.283185482025146484375 * loopT));
    }
    bool temp_var_logical = true;
    if (!(relativeAngle <= sweep))
    {
        temp_var_logical = progress >= 0.999989986419677734375;
    }
    if (temp_var_logical)
    {
        return fast::clamp(relativeAngle / sweep, 0.0, 1.0);
    }
    float outerRadius = precise::max(precise::min(halfSize.x, halfSize.y), 0.5);
    float halfStroke = fast::clamp(pc.uvRect.y * 0.5, 0.0, outerRadius);
    float centerRadius = precise::max(outerRadius - halfStroke, 0.0);
    float temp_var_ternary;
    if (pc.uvRect.w >= 0.0)
    {
        temp_var_ternary = 1.0;
    }
    else
    {
        temp_var_ternary = -1.0;
    }
    float direction = temp_var_ternary;
    float2 startPoint = float2(cos(pc.uvRect.z), sin(pc.uvRect.z)) * centerRadius;
    float endAngle = pc.uvRect.z + (direction * sweep);
    float2 endPoint = float2(cos(endAngle), sin(endAngle)) * centerRadius;
    float temp_var_ternary_1;
    if (length(p - startPoint) <= length(p - endPoint))
    {
        temp_var_ternary_1 = 0.0;
    }
    else
    {
        temp_var_ternary_1 = 1.0;
    }
    return temp_var_ternary_1;
}

static inline __attribute__((always_inline))
float4 fill_color(thread const float2& uv, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    if ((pc.data.y & 33554432u) != 0u)
    {
        float2 delta = (uv - pc.color1.xy) * pc.rect.zw;
        float r = length(delta) / precise::max(pc.color1.z, 0.5);
        float feather = exp(((-2.0) * r) * r);
        return float4(pc.color0.xyz, pc.color1.w + ((pc.color0.w * feather) * (1.0 - pc.color1.w)));
    }
    if ((pc.data.y & 1u) == 0u)
    {
        return pc.color0;
    }
    if (vibrance_primitive_type(pc) == 11u)
    {
        float param_var_y = uv.y;
        float4 param_var_first = pc.uvRect;
        float4 param_var_second = pc.color2;
        return mix(pc.color0, pc.color1, float4(liquid_union_gradient(param_var_y, param_var_first, param_var_second)));
    }
    if (vibrance_primitive_type(pc) == 9u)
    {
        return mix(pc.color0, pc.color1, float4(fast::clamp(uv.y, 0.0, 1.0)));
    }
    if (vibrance_primitive_type(pc) == 8u)
    {
        float2 pixel = pc.rect.xy + (fast::clamp(uv, float2(0.0), float2(1.0)) * pc.rect.zw);
        float2 param_var_pixel = pixel;
        return mix(pc.color0, pc.color1, float4(circular_progress_gradient_t(param_var_pixel, pc)));
    }
    float2 a = pc.uvRect.xy;
    float2 b = pc.uvRect.zw;
    if ((pc.data.y & 2048u) != 0u)
    {
        float radius = precise::max(length(b - a), 9.9999997473787516355514526367188e-05);
        float t = fast::clamp(length(uv - a) / radius, 0.0, 1.0);
        t = smoothstep(0.0, 1.0, t);
        return mix(pc.color0, pc.color1, float4(t));
    }
    float2 axis = b - a;
    float denom = precise::max(dot(axis, axis), 9.9999997473787516355514526367188e-05);
    float t_1 = fast::clamp(dot(uv - a, axis) / denom, 0.0, 1.0);
    return mix(pc.color0, pc.color1, float4(t_1));
}

static inline __attribute__((always_inline))
float glass_clamp(thread const float& value, thread const float& low, thread const float& high)
{
    return precise::min(precise::max(value, low), high);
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
float4 desktop_liquid_rim(thread const float4& body, thread const float2& pixel, thread const float& _distance, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    uint settings = uint(-pc.effect0.y);
    float width = precise::max(float(settings >> (17u & 31u)) / 8.0, 0.5);
    if (_distance < ((-8.0) * width))
    {
        return body;
    }
    float strength = float(settings & 255u) / 255.0;
    uint phase = (settings >> (8u & 31u)) & 511u;
    float2 dx = float2(0.5, 0.0);
    float2 dy = float2(0.0, 0.5);
    float2 param_var_pixel = pixel + dx;
    float2 param_var_pixel_1 = pixel - dx;
    float2 param_var_pixel_2 = pixel + dy;
    float2 param_var_pixel_3 = pixel - dy;
    float2 normal = float2(shape_sdf(param_var_pixel, pc) - shape_sdf(param_var_pixel_1, pc), shape_sdf(param_var_pixel_2, pc) - shape_sdf(param_var_pixel_3, pc));
    normal /= float2(precise::max(length(normal), 9.9999997473787516355514526367188e-05));
    float temp_var_ternary;
    if (phase == 0u)
    {
        temp_var_ternary = 1.0;
    }
    else
    {
        temp_var_ternary = 0.699999988079071044921875 + (0.300000011920928955078125 * cos((((float(phase - 1u) * 6.283185482025146484375) / 255.0) + (((pixel.x - pc.rect.x) / pc.rect.z) * 3.1415927410125732421875)) + (normal.y * 0.800000011920928955078125)));
    }
    float light = temp_var_ternary;
    float param_var_distance = _distance;
    float param_var_width = width;
    float param_var_normalX = normal.x;
    float param_var_normalY = normal.y;
    float param_var_strength = strength;
    float param_var_light = light;
    bool param_var_painted = false;
    float highlight;
    float shade;
    glass_rim_response(param_var_distance, param_var_width, param_var_normalX, param_var_normalY, param_var_strength, param_var_light, param_var_painted, highlight, shade);
    highlight *= 0.23999999463558197021484375;
    float base = body.w * ((1.0 - highlight) - shade);
    float alpha = (base + highlight) + shade;
    return float4(((body.xyz * base) + float3(highlight)) / float3(precise::max(alpha, 9.9999997473787516355514526367188e-05)), alpha);
}

static inline __attribute__((always_inline))
float4 compose_shape_layers(thread const float4& body, thread const float& bodyCoverage, thread const float4& outline, thread const float& outlineCoverage)
{
    float bodyAlpha = body.w * bodyCoverage;
    float outlineAlpha = outline.w * outlineCoverage;
    float alpha = bodyAlpha + outlineAlpha;
    if (alpha <= 9.9999997473787516355514526367188e-05)
    {
        return float4(0.0);
    }
    float3 premultiplied = (body.xyz * bodyAlpha) + (outline.xyz * outlineAlpha);
    return float4(premultiplied / float3(alpha), alpha);
}

static inline __attribute__((always_inline))
float4 shade_shape_sample(thread const float2& samplePoint, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_pixel = samplePoint;
    SurfacePoint surface = surface_point_for_pixel(param_var_pixel, pc);
    if (!bool(surface.inside))
    {
        return float4(0.0);
    }
    float2 localPixel = pc.rect.xy + (surface.uv * pc.rect.zw);
    float2 param_var_pixel_1 = localPixel;
    float sdf = shape_sdf(param_var_pixel_1, pc);
    float softness = precise::max(pc.effect0.z, 0.5);
    float2 param_var_pixel_2 = samplePoint;
    float param_var_softness = softness;
    float maskAlpha = shape_mask_alpha(param_var_pixel_2, param_var_softness, pc);
    if (maskAlpha <= 0.001000000047497451305389404296875)
    {
        return float4(0.0);
    }
    bool smoothEdges = (pc.data.y & 4u) != 0u;
    float temp_var_ternary;
    if (smoothEdges)
    {
        temp_var_ternary = smoothstep(softness, -softness, sdf);
    }
    else
    {
        float temp_var_ternary_1;
        if (sdf <= 0.0)
        {
            temp_var_ternary_1 = 1.0;
        }
        else
        {
            temp_var_ternary_1 = 0.0;
        }
        temp_var_ternary = temp_var_ternary_1;
    }
    float fillAlpha = temp_var_ternary;
    float outlineWidth = precise::max(pc.effect0.y, 0.0);
    float temp_var_ternary_2;
    if (outlineWidth > 0.0)
    {
        float temp_var_ternary_3;
        if (smoothEdges)
        {
            temp_var_ternary_3 = smoothstep(softness, -softness, sdf + outlineWidth);
        }
        else
        {
            float temp_var_ternary_4;
            if ((sdf + outlineWidth) <= 0.0)
            {
                temp_var_ternary_4 = 1.0;
            }
            else
            {
                temp_var_ternary_4 = 0.0;
            }
            temp_var_ternary_3 = temp_var_ternary_4;
        }
        temp_var_ternary_2 = temp_var_ternary_3;
    }
    else
    {
        temp_var_ternary_2 = fillAlpha;
    }
    float innerAlpha = temp_var_ternary_2;
    float outlineAlpha = precise::max(fillAlpha - innerAlpha, 0.0);
    float temp_var_ternary_5;
    if (outlineWidth > 0.0)
    {
        temp_var_ternary_5 = innerAlpha;
    }
    else
    {
        temp_var_ternary_5 = fillAlpha;
    }
    float bodyCoverage = temp_var_ternary_5;
    float2 param_var_pixel_3 = localPixel;
    float param_var_outlineWidth = outlineWidth;
    float param_var_softness_1 = softness;
    float topOutlineFactor = top_outline_factor_for_notch(param_var_pixel_3, param_var_outlineWidth, param_var_softness_1, pc);
    bodyCoverage = mix(fillAlpha, bodyCoverage, topOutlineFactor);
    outlineAlpha *= topOutlineFactor;
    float2 uv = fast::clamp(surface.uv, float2(0.0), float2(1.0));
    float2 param_var_uv = uv;
    float4 body = fill_color(param_var_uv, pc);
    if ((pc.data.y & 8192u) != 0u)
    {
        float4 param_var_body = body;
        float2 param_var_pixel_4 = localPixel;
        float param_var_distance = sdf;
        body = desktop_liquid_rim(param_var_body, param_var_pixel_4, param_var_distance, pc);
    }
    float4 outline = pc.color2;
    if ((pc.data.y & 2147483648u) != 0u)
    {
        outline = float4(1.0, 1.0, 1.0, float((pc.data.z >> (12u & 31u)) & 255u) / 255.0);
    }
    if ((pc.data.y & 1073741824u) != 0u)
    {
        bodyCoverage = fillAlpha;
        outlineAlpha = 0.0;
    }
    float4 param_var_body_1 = body;
    float param_var_bodyCoverage = bodyCoverage;
    float4 param_var_outline = outline;
    float param_var_outlineCoverage = outlineAlpha;
    float4 src = compose_shape_layers(param_var_body_1, param_var_bodyCoverage, param_var_outline, param_var_outlineCoverage);
    src.w *= (maskAlpha * pc.effect0.w);
    float4 temp_var_ternary_6;
    if (src.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary_6 = src;
    }
    else
    {
        temp_var_ternary_6 = float4(0.0);
    }
    return temp_var_ternary_6;
}

static inline __attribute__((always_inline))
void accumulate_shape_sample(thread const float2& samplePoint, thread const float& weight, thread float3& premultiplied, thread float& alpha, thread float& weightSum, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_samplePoint = samplePoint;
    float4 sampleColor = shade_shape_sample(param_var_samplePoint, pc);
    premultiplied += ((sampleColor.xyz * sampleColor.w) * weight);
    alpha += (sampleColor.w * weight);
    weightSum += weight;
}

static inline __attribute__((always_inline))
float4 resolve_accumulated_shape(thread float3& premultiplied, thread float& alpha, thread const float& weightSum)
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
float4 resolve_filtered_shape(thread const float2& pixelCenter, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_pixelCenter = pixelCenter;
    if (constant_solid_interior(param_var_pixelCenter, pc))
    {
        float2 param_var_samplePoint = pixelCenter;
        return shade_shape_sample(param_var_samplePoint, pc);
    }
    float3 premultiplied = float3(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float2 param_var_samplePoint_1 = pixelCenter + float2(-0.375, -0.125);
    float param_var_weight = 0.25;
    accumulate_shape_sample(param_var_samplePoint_1, param_var_weight, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_2 = pixelCenter + float2(0.125, -0.375);
    float param_var_weight_1 = 0.25;
    accumulate_shape_sample(param_var_samplePoint_2, param_var_weight_1, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_3 = pixelCenter + float2(-0.125, 0.375);
    float param_var_weight_2 = 0.25;
    accumulate_shape_sample(param_var_samplePoint_3, param_var_weight_2, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_4 = pixelCenter + float2(0.375, 0.125);
    float param_var_weight_3 = 0.25;
    accumulate_shape_sample(param_var_samplePoint_4, param_var_weight_3, premultiplied, alpha, weightSum, pc);
    float3 param_var_premultiplied = premultiplied;
    float param_var_alpha = alpha;
    float param_var_weightSum = weightSum;
    float4 _656 = resolve_accumulated_shape(param_var_premultiplied, param_var_alpha, param_var_weightSum);
    return _656;
}

static inline __attribute__((always_inline))
float4 resolve_transformed_shape(thread const float2& pixelCenter, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float2 param_var_pixelCenter = pixelCenter;
    return resolve_filtered_shape(param_var_pixelCenter, pc);
}

static inline __attribute__((always_inline))
float4 resolve_blurred_shape(thread const float2& pixelCenter, constant type_ConstantBuffer_Renderer2DConstants& pc)
{
    float radius = fast::clamp(pc.effect0.z, 0.0, 40.0);
    if (radius <= 0.5)
    {
        float2 param_var_samplePoint = pixelCenter;
        return shade_shape_sample(param_var_samplePoint, pc);
    }
    float3 premultiplied = float3(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float nearRadius = radius * 0.36000001430511474609375;
    float midRadius = radius * 0.62000000476837158203125;
    float farRadius = radius * 0.89999997615814208984375;
    float2 param_var_samplePoint_1 = pixelCenter;
    float param_var_weight = 0.180000007152557373046875;
    accumulate_shape_sample(param_var_samplePoint_1, param_var_weight, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_2 = pixelCenter + float2(nearRadius, 0.0);
    float param_var_weight_1 = 0.100000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_2, param_var_weight_1, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_3 = pixelCenter + float2(-nearRadius, 0.0);
    float param_var_weight_2 = 0.100000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_3, param_var_weight_2, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_4 = pixelCenter + float2(0.0, nearRadius);
    float param_var_weight_3 = 0.100000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_4, param_var_weight_3, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_5 = pixelCenter + float2(0.0, -nearRadius);
    float param_var_weight_4 = 0.100000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_5, param_var_weight_4, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_6 = pixelCenter + float2(midRadius, midRadius);
    float param_var_weight_5 = 0.070000000298023223876953125;
    accumulate_shape_sample(param_var_samplePoint_6, param_var_weight_5, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_7 = pixelCenter + float2(-midRadius, midRadius);
    float param_var_weight_6 = 0.070000000298023223876953125;
    accumulate_shape_sample(param_var_samplePoint_7, param_var_weight_6, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_8 = pixelCenter + float2(midRadius, -midRadius);
    float param_var_weight_7 = 0.070000000298023223876953125;
    accumulate_shape_sample(param_var_samplePoint_8, param_var_weight_7, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_9 = pixelCenter + float2(-midRadius, -midRadius);
    float param_var_weight_8 = 0.070000000298023223876953125;
    accumulate_shape_sample(param_var_samplePoint_9, param_var_weight_8, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_10 = pixelCenter + float2(farRadius, 0.0);
    float param_var_weight_9 = 0.0350000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_10, param_var_weight_9, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_11 = pixelCenter + float2(-farRadius, 0.0);
    float param_var_weight_10 = 0.0350000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_11, param_var_weight_10, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_12 = pixelCenter + float2(0.0, farRadius);
    float param_var_weight_11 = 0.0350000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_12, param_var_weight_11, premultiplied, alpha, weightSum, pc);
    float2 param_var_samplePoint_13 = pixelCenter + float2(0.0, -farRadius);
    float param_var_weight_12 = 0.0350000001490116119384765625;
    accumulate_shape_sample(param_var_samplePoint_13, param_var_weight_12, premultiplied, alpha, weightSum, pc);
    float3 param_var_premultiplied = premultiplied;
    float param_var_alpha = alpha;
    float param_var_weightSum = weightSum;
    float4 _614 = resolve_accumulated_shape(param_var_premultiplied, param_var_alpha, param_var_weightSum);
    return _614;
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
    uint2 _235 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _235.x;
    screenSizeDimensions.y = _235.y;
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
    bool transformed = (pc.data.y & 4096u) != 0u;
    bool effect1Reserved = (pc.data.y & (4096u | 32768u)) != 0u;
    float4 shapeParams = own_shape_parameters(pc);
    float4 param_var_shapeParams = shapeParams;
    float boundsPad = (precise::max(pc.effect0.y, 0.0) + pc.effect0.z) + primitive_bounds_padding(param_var_shapeParams, pc);
    bool temp_var_logical_3 = false;
    if (!transformed)
    {
        bool temp_var_logical_4 = true;
        if (!(p.x < (pc.rect.x - boundsPad)))
        {
            temp_var_logical_4 = p.y < (pc.rect.y - boundsPad);
        }
        bool temp_var_logical_5 = true;
        if (!temp_var_logical_4)
        {
            temp_var_logical_5 = p.x > ((pc.rect.x + pc.rect.z) + boundsPad);
        }
        bool temp_var_logical_6 = true;
        if (!temp_var_logical_5)
        {
            temp_var_logical_6 = p.y > ((pc.rect.y + pc.rect.w) + boundsPad);
        }
        temp_var_logical_3 = temp_var_logical_6;
    }
    if (temp_var_logical_3)
    {
        return;
    }
    bool temp_var_logical_7 = false;
    if ((pc.data.y & 32u) != 0u)
    {
        temp_var_logical_7 = pc.effect0.z > 0.5;
    }
    bool foregroundBlur = temp_var_logical_7;
    float4 temp_var_ternary;
    if (transformed)
    {
        float2 param_var_pixelCenter = p;
        temp_var_ternary = resolve_transformed_shape(param_var_pixelCenter, pc);
    }
    else
    {
        float4 temp_var_ternary_1;
        if (foregroundBlur)
        {
            float2 param_var_pixelCenter_1 = p;
            temp_var_ternary_1 = resolve_blurred_shape(param_var_pixelCenter_1, pc);
        }
        else
        {
            float2 param_var_pixelCenter_2 = p;
            temp_var_ternary_1 = resolve_filtered_shape(param_var_pixelCenter_2, pc);
        }
        temp_var_ternary = temp_var_ternary_1;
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

kernel void shape_2d_comp(constant type_ConstantBuffer_Renderer2DConstants& pc [[buffer(0)]], texture2d<float, access::read_write> colorBuffer [[texture(0)]], uint3 gl_NumWorkGroups [[threadgroups_per_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, gl_NumWorkGroups, colorBuffer, pc);
}
