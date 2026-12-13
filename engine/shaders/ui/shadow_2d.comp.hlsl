// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#define VIBRANCE_DISPATCH_GROUPS
#include "common/bindings.hlsli"
#include "common/sdf.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"
#include "common/renderer2d_constants.hlsli"
#include "common/math.hlsli"

static const uint STYLE_CORNER_RADII = 1u << 16;
static const uint STYLE_SHADOW_OUTSIDE_ONLY = 1u << 23;
static const uint STYLE_SHADOW_EXCLUDE_SHAPE_EXTENSIONS = 1u << 24;

static const uint PRIMITIVE_RECTANGLE = 1u;
static const uint PRIMITIVE_ELLIPSE = 3u;
static const uint PRIMITIVE_SQUIRCLE = 6u;
static const uint PRIMITIVE_NOTCHED_SQUIRCLE = 7u;
static const uint PRIMITIVE_CIRCULAR_PROGRESS = 8u;
static const float TWO_PI = 6.28318530718;

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);

VIBRANCE_PUSH_CONSTANT(Renderer2DConstants, pc);

uint primitive_type() { return pc.data.x & 255u; }

int2 dispatch_origin() {
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> 16u) & 65535u));
}

float4 unpack_corner_radii(uint packed) {
    return float4(
        float(packed & 255u),
        float((packed >> 8u) & 255u),
        float((packed >> 16u) & 255u),
        float((packed >> 24u) & 255u)
    );
}

float notch_flare_size(float2 size, float amount, float depth) {
    const float morphThreshold = 0.85;
    float progress = clamp((clamp(amount, 0.0, 1.0) - morphThreshold) / (1.0 - morphThreshold), 0.0, 1.0);
    float depthTarget = depth > 0.5 ? depth : clamp(size.y * 0.62, 0.0, 92.0);
    float flareTarget = clamp(depthTarget * 0.18, 0.0, size.y * 0.5);
    float sizeRatio = clamp((size.y * 0.5) / max(flareTarget, 0.001), 0.0, 1.0);
    float flareT = sizeRatio * progress;
    return flareTarget * flareT * flareT;
}

float sd_dynamic_notch(float2 p, float2 halfSize, float radius, float amount, float squircleAmount, float power, float depth) {
    const float morphThreshold = 0.85;
    float topRadius = radius * clamp(1.0 - clamp(amount, 0.0, 1.0) / morphThreshold, 0.0, 1.0);
    float flare = notch_flare_size(halfSize * 2.0, amount, depth);
    float bottomRadius = clamp(radius, 0.0, min(halfSize.x, halfSize.y));
    float body = sd_squircle_box_corners(
        p,
        halfSize,
        float4(topRadius, topRadius, bottomRadius, bottomRadius),
        max(squircleAmount, clamp(amount, 0.0, 1.0)),
        power);
    if (flare <= 0.05) {
        return body;
    }

    float2 topCenter = float2(0.0, -halfSize.y + flare * 0.5);
    float topBar = sd_box(p - topCenter, float2(halfSize.x + flare, flare * 0.5));
    float leftCutout = length(p - float2(-halfSize.x - flare, -halfSize.y + flare)) - flare;
    float rightCutout = length(p - float2(halfSize.x + flare, -halfSize.y + flare)) - flare;
    float topFlares = max(topBar, max(-leftCutout, -rightCutout));
    return min(body, topFlares);
}

float sd_notched_squircle(
    float2 pixel,
    float4 rect,
    float cornerRadius,
    float squircleAmount,
    float squirclePower,
    float notchAmount,
    float notchDepthOverride) {
    float2 size = max(rect.zw, (float2)(1.0));
    float amount = clamp(notchAmount, 0.0, 1.0);
    float autoDepth = clamp(size.y * 0.62, 0.0, 92.0);
    float requestedDepth = notchDepthOverride > 0.5 ? notchDepthOverride : autoDepth;
    if (amount <= 0.01) {
        float2 halfSize = max(size * 0.5, (float2)(0.5));
        float2 center = rect.xy + halfSize;
        float2 p = pixel - center;
        return sd_squircle_box(p, halfSize, clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y)), squircleAmount, squirclePower);
    }

    float2 halfSize = max(size * 0.5, (float2)(0.5));
    float2 center = rect.xy + halfSize;
    float radius = clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y));
    return sd_dynamic_notch(
        pixel - center,
        halfSize,
        radius,
        amount,
        squircleAmount,
        squirclePower,
        requestedDepth);
}

float positive_angle(float angle) {
    return positive_modulo(positive_modulo(angle, TWO_PI) + TWO_PI, TWO_PI);
}

float sd_circular_progress(float2 pixel, float4 rect, float4 arcParams) {
    float progress = clamp(arcParams.x, 0.0, 1.0);
    if (progress <= 0.00001) {
        return 1000000.0;
    }

    float2 halfSize = max(rect.zw * 0.5, (float2)(0.5));
    float2 p = pixel - (rect.xy + halfSize);
    float outerRadius = max(min(halfSize.x, halfSize.y), 0.5);
    float halfStroke = clamp(arcParams.y * 0.5, 0.0, outerRadius);
    float centerRadius = max(outerRadius - halfStroke, 0.0);
    float ringSdf = abs(length(p) - centerRadius) - halfStroke;
    if (progress >= 0.99999) {
        return ringSdf;
    }

    float angle = atan2(p.y, p.x);
    float relativeAngle = arcParams.w >= 0.0
        ? positive_angle(angle - arcParams.z)
        : positive_angle(arcParams.z - angle);
    float sweep = TWO_PI * progress;
    if (relativeAngle <= sweep) {
        return ringSdf;
    }

    float direction = arcParams.w >= 0.0 ? 1.0 : -1.0;
    float2 startPoint = centerRadius * float2(cos(arcParams.z), sin(arcParams.z));
    float endAngle = arcParams.z + direction * sweep;
    float2 endPoint = centerRadius * float2(cos(endAngle), sin(endAngle));
    return min(length(p - startPoint), length(p - endPoint)) - halfStroke;
}

float shadow_sdf_for(float2 pixel, float4 rect, float cornerRadius, float4 cornerRadii) {
    float2 halfSize = max(rect.zw * 0.5, (float2)(0.5));
    float2 center = rect.xy + halfSize;
    float2 p = pixel - center;

    if (primitive_type() == PRIMITIVE_CIRCULAR_PROGRESS) {
        return sd_circular_progress(pixel, rect, pc.uvRect);
    }

    if (primitive_type() == PRIMITIVE_ELLIPSE) {
        float2 q = p / halfSize;
        return (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    }

    float radius = primitive_type() == PRIMITIVE_RECTANGLE ? 0.0 : clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y));
    float squircleAmount = clamp(pc.effect1.x, 0.0, 1.0);
    float squirclePower = clamp(pc.effect1.y <= 0.001 ? 4.0 : pc.effect1.y, 2.0, 5.0);
    if (primitive_type() == PRIMITIVE_SQUIRCLE) {
        return sd_squircle_box(p, halfSize, radius, squircleAmount, squirclePower);
    }
    if (primitive_type() == PRIMITIVE_NOTCHED_SQUIRCLE) {
        return sd_notched_squircle(
            pixel,
            rect,
            radius,
            squircleAmount,
            squirclePower,
            pc.effect1.z,
            pc.effect1.w);
    }
    if (primitive_type() != PRIMITIVE_RECTANGLE && (pc.data.y & STYLE_CORNER_RADII) != 0u) {
        return sd_rounded_box_corners(p, halfSize, cornerRadii);
    }
    return sd_rounded_box(p, halfSize, radius);
}

float shadow_sdf(float2 pixel) {
    if ((pc.data.y & STYLE_SHADOW_EXCLUDE_SHAPE_EXTENSIONS) != 0u &&
        primitive_type() == PRIMITIVE_NOTCHED_SQUIRCLE) {
        float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
        float2 p = pixel - (pc.rect.xy + halfSize);
        float radius = clamp(pc.effect0.x, 0.0, min(halfSize.x, halfSize.y));
        return sd_squircle_box(
            p,
            halfSize,
            radius,
            clamp(pc.effect1.x, 0.0, 1.0),
            clamp(pc.effect1.y <= 0.001 ? 4.0 : pc.effect1.y, 2.0, 5.0));
    }
    return shadow_sdf_for(
        pixel,
        pc.rect,
        pc.effect0.x,
        unpack_corner_radii(pc.data.z));
}

float primitive_bounds_padding() {
    if (primitive_type() != PRIMITIVE_NOTCHED_SQUIRCLE) {
        return 0.0;
    }
    return notch_flare_size(max(pc.rect.zw, (float2)(1.0)), pc.effect1.z, pc.effect1.w) + 6.0;
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {

    uint tail = (pc.data.x >> 8u);
    uint2 exactExtent = dispatchGroups.xy * 8u -
        uint2(tail & 7u, (tail >> 3u) & 7u);
    if (any((dispatchThread.xy >= exactExtent))) return;
    int2 pixel = dispatch_origin() + (int2)(dispatchThread.xy);
    VIBRANCE_IMAGE_SIZE(colorBuffer, screenSize);
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= screenSize.x || pixel.y >= screenSize.y) {
        return;
    }

    float2 p = (float2)(pixel) + (float2)(0.5);
    float blurRadius = max(pc.effect0.y, 0.5);
    float boundsPad = blurRadius + primitive_bounds_padding();
    if (p.x < pc.rect.x - boundsPad ||
        p.y < pc.rect.y - boundsPad ||
        p.x > pc.rect.x + pc.rect.z + boundsPad ||
        p.y > pc.rect.y + pc.rect.w + boundsPad) {
        return;
    }

    float sdf = shadow_sdf(p);
    float alpha = (1.0 - smoothstep(-blurRadius, blurRadius, sdf)) * pc.color0.a * pc.effect0.w;
    if ((pc.data.y & STYLE_SHADOW_OUTSIDE_ONLY) != 0u) {
        float sourceCornerRadius = max(pc.effect0.x - pc.effect0.z, 0.0);
        float sourceSdf = shadow_sdf_for(p, pc.color1, sourceCornerRadius, pc.color2);
        float clipFeather = clamp(blurRadius * 0.08, 0.75, 2.0);
        alpha *= smoothstep(-clipFeather, clipFeather, sourceSdf);
    }
    if (alpha <= 0.001) {
        return;
    }

    float4 shadow = float4(pc.color0.rgb, alpha);
    float4 dst = colorBuffer[pixel];
    colorBuffer[pixel] = blend_over(dst, shadow);
}
