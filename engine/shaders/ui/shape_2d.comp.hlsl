// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#define VIBRANCE_DISPATCH_GROUPS
#include "common/bindings.hlsli"
#include "common/sdf.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"
#include "common/renderer2d_constants.hlsli"
#include "common/math.hlsli"
#include "vibranceUI/graphics/liquid_glass.hlsli"

static const uint STYLE_GRADIENT = 1u << 0;
static const uint STYLE_OUTLINE = 1u << 1;
static const uint STYLE_SDF_EDGES = 1u << 2;
static const uint STYLE_BLUR = 1u << 5;
static const uint STYLE_RADIAL_GRADIENT = 1u << 11;
static const uint STYLE_LIQUID_CONTACT = 1u << 25;
static const uint STYLE_TRANSFORM_2_5D = 1u << 12;
static const uint STYLE_DESKTOP_LIQUID_RIM = 1u << 13;
static const uint STYLE_SHAPE_MASK_SAMPLE_COVERAGE = 1u << 14;
static const uint STYLE_SHAPE_MASK = 1u << 15;
static const uint STYLE_SHAPE_CUTOUT = 1u << 29;
static const uint STYLE_LIQUID_RIM = 1u << 30;
static const uint STYLE_MASKED_LIQUID_SHAPE_PARAMS = 1u << 31;
static const uint STYLE_CORNER_RADII = 1u << 16;

static const uint PRIMITIVE_RECTANGLE = 1u;
static const uint PRIMITIVE_ROUNDED_RECTANGLE = 2u;
static const uint PRIMITIVE_ELLIPSE = 3u;
static const uint PRIMITIVE_SQUIRCLE = 6u;
static const uint PRIMITIVE_NOTCHED_SQUIRCLE = 7u;
static const uint PRIMITIVE_CIRCULAR_PROGRESS = 8u;
static const uint PRIMITIVE_LIQUID_BRIDGE = 9u;
static const uint PRIMITIVE_LIQUID_UNION = 11u;
static const float TWO_PI = 6.28318530718;
static const uint MASK_RADIUS_BITS = 255u;
static const uint MASK_PRIMITIVE_SHIFT = 8u;
static const uint MASK_AMOUNT_SHIFT = 12u;
static const uint MASK_POWER_SHIFT = 16u;
static const uint MASK_NOTCH_AMOUNT_SHIFT = 20u;
static const uint MASK_NOTCH_DEPTH_SHIFT = 24u;

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);

VIBRANCE_PUSH_CONSTANT(Renderer2DConstants, pc);

uint primitive_type() { return pc.data.x & 255u; }

struct SurfacePoint {
    bool inside;
    float2 uv;
};

int2 dispatch_origin() {
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> 16u) & 65535u));
}

SurfacePoint make_surface_point(bool inside, float2 uv) {
    SurfacePoint samplePoint;
    samplePoint.inside = inside;
    samplePoint.uv = uv;
    return samplePoint;
}

float3 project_surface_corner(float2 uv) {
    float3 p = float3((uv - (float2)(0.5)) * pc.rect.zw, 0.0);

    float pitchCos = cos(pc.effect1.y);
    float pitchSin = sin(pc.effect1.y);
    p = float3(p.x, p.y * pitchCos - p.z * pitchSin, p.y * pitchSin + p.z * pitchCos);

    float yawCos = cos(pc.effect1.z);
    float yawSin = sin(pc.effect1.z);
    p = float3(p.x * yawCos + p.z * yawSin, p.y, -p.x * yawSin + p.z * yawCos);

    float perspective = max(pc.effect1.w, 0.0);
    float q = 1.0;
    if (perspective > 0.001) {
        float cameraDistance = max(min(pc.rect.z, pc.rect.w), 1.0) / perspective;
        q = cameraDistance / max(cameraDistance + p.z, 1.0);
    }

    float2 projected = p.xy * q;
    float zCos = cos(pc.effect1.x);
    float zSin = sin(pc.effect1.x);
    projected = float2(
        projected.x * zCos - projected.y * zSin,
        projected.x * zSin + projected.y * zCos
    );

    return float3(pc.rect.xy + pc.rect.zw * 0.5 + projected, q);
}

float3 barycentric_coords(float2 p, float2 a, float2 b, float2 c) {
    float2 v0 = b - a;
    float2 v1 = c - a;
    float2 v2 = p - a;
    float denom = v0.x * v1.y - v1.x * v0.y;
    if (abs(denom) <= 0.0001) {
        return (float3)(-1.0);
    }

    float v = (v2.x * v1.y - v1.x * v2.y) / denom;
    float w = (v0.x * v2.y - v2.x * v0.y) / denom;
    return float3(1.0 - v - w, v, w);
}

bool barycentric_inside(float3 bary) {
    return bary.x >= -0.001 && bary.y >= -0.001 && bary.z >= -0.001;
}

float2 perspective_uv(float3 bary, float2 uv0, float2 uv1, float2 uv2, float q0, float q1, float q2) {
    float denom = max(bary.x * q0 + bary.y * q1 + bary.z * q2, 0.0001);
    return (uv0 * bary.x * q0 + uv1 * bary.y * q1 + uv2 * bary.z * q2) / denom;
}

SurfacePoint surface_point_for_pixel(float2 pixel) {
    if ((pc.data.y & STYLE_TRANSFORM_2_5D) == 0u) {
        return make_surface_point(true, (pixel - pc.rect.xy) / max(pc.rect.zw, (float2)(1.0)));
    }

    float3 p00 = project_surface_corner(float2(0.0, 0.0));
    float3 p10 = project_surface_corner(float2(1.0, 0.0));
    float3 p11 = project_surface_corner(float2(1.0, 1.0));
    float3 p01 = project_surface_corner(float2(0.0, 1.0));

    float3 tri0 = barycentric_coords(pixel, p00.xy, p10.xy, p11.xy);
    if (barycentric_inside(tri0)) {
        float2 uv = perspective_uv(tri0, float2(0.0, 0.0), float2(1.0, 0.0), float2(1.0, 1.0), p00.z, p10.z, p11.z);
        return make_surface_point(true, uv);
    }

    float3 tri1 = barycentric_coords(pixel, p00.xy, p11.xy, p01.xy);
    if (barycentric_inside(tri1)) {
        float2 uv = perspective_uv(tri1, float2(0.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0), p00.z, p11.z, p01.z);
        return make_surface_point(true, uv);
    }

    return make_surface_point(false, (float2)(0.0));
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

float circular_progress_relative_angle(float2 p, float4 arcParams) {
    float angle = atan2(p.y, p.x);
    return arcParams.w >= 0.0
        ? positive_angle(angle - arcParams.z)
        : positive_angle(arcParams.z - angle);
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

    float sweep = TWO_PI * progress;
    float relativeAngle = circular_progress_relative_angle(p, arcParams);
    if (relativeAngle <= sweep) {
        return ringSdf;
    }

    float direction = arcParams.w >= 0.0 ? 1.0 : -1.0;
    float2 startPoint = centerRadius * float2(cos(arcParams.z), sin(arcParams.z));
    float endAngle = arcParams.z + direction * sweep;
    float2 endPoint = centerRadius * float2(cos(endAngle), sin(endAngle));
    return min(length(p - startPoint), length(p - endPoint)) - halfStroke;
}

float sd_liquid_bridge(float2 p, float2 halfSize, float amount) {
    float radius = max(halfSize.y, 0.5);
    float centerOffset = max(halfSize.x - radius, 0.0);
    float2 source = p - float2(-centerOffset, 0.0);
    float left = length(source) - radius;
    float right = length(p - float2(centerOffset, 0.0)) - radius;
    float centerDistance = centerOffset * 2.0;
    float surfaceGap = max(centerDistance - radius * 2.0, 0.0);
    float easedAmount = smoothstep(0.0, 1.0, clamp(amount, 0.0, 1.0));
    float separationFactor = smoothstep(0.0, radius * 0.9, centerDistance);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.9, surfaceGap);

    float neckBand = 1.0 - smoothstep(radius * 0.65, radius, abs(p.y));
    float smoothing = radius * 1.6 * easedAmount * separationFactor *
        proximity * neckBand;
    if (smoothing <= 0.001) {
        return min(left, right);
    }
    float blend = clamp(0.5 + 0.5 * (right - left) / smoothing, 0.0, 1.0);
    return lerp(right, left, blend) - smoothing * blend * (1.0 - blend);
}

float circular_progress_gradient_t(float2 pixel) {
    float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
    float2 p = pixel - (pc.rect.xy + halfSize);
    float progress = clamp(pc.uvRect.x, 0.0, 1.0);
    float sweep = max(TWO_PI * progress, 0.00001);
    float relativeAngle = circular_progress_relative_angle(p, pc.uvRect);
    if (progress >= 0.99999) {

        float loopT = clamp(relativeAngle / TWO_PI, 0.0, 1.0);
        return 0.5 - 0.5 * cos(TWO_PI * loopT);
    }
    if (relativeAngle <= sweep || progress >= 0.99999) {
        return clamp(relativeAngle / sweep, 0.0, 1.0);
    }

    float outerRadius = max(min(halfSize.x, halfSize.y), 0.5);
    float halfStroke = clamp(pc.uvRect.y * 0.5, 0.0, outerRadius);
    float centerRadius = max(outerRadius - halfStroke, 0.0);
    float direction = pc.uvRect.w >= 0.0 ? 1.0 : -1.0;
    float2 startPoint = centerRadius * float2(cos(pc.uvRect.z), sin(pc.uvRect.z));
    float endAngle = pc.uvRect.z + direction * sweep;
    float2 endPoint = centerRadius * float2(cos(endAngle), sin(endAngle));
    return length(p - startPoint) <= length(p - endPoint) ? 0.0 : 1.0;
}

#include "common/liquid_union.hlsli"

float primitive_sdf(
    float2 pixel,
    float4 rect,
    uint primitive,
    float cornerRadius,
    float4 cornerRadii,
    bool useCornerRadii,
    float4 shapeParams) {
    float2 halfSize = max(rect.zw * 0.5, (float2)(0.5));
    float2 center = rect.xy + halfSize;
    float2 p = pixel - center;

    if (primitive == PRIMITIVE_ELLIPSE) {
        float2 q = p / halfSize;
        return (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    }

    float radius = primitive == PRIMITIVE_RECTANGLE ? 0.0 : clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y));
    float squircleAmount = clamp(shapeParams.x, 0.0, 1.0);
    float squirclePower = clamp(shapeParams.y <= 0.001 ? 4.0 : shapeParams.y, 2.0, 5.0);
    if (primitive == PRIMITIVE_SQUIRCLE) {
        return useCornerRadii ? sd_squircle_box_corners(p, halfSize, cornerRadii, squircleAmount, squirclePower) :
            sd_squircle_box(p, halfSize, radius, squircleAmount, squirclePower);
    }
    if (primitive == PRIMITIVE_NOTCHED_SQUIRCLE) {
        return sd_notched_squircle(
            pixel,
            rect,
            radius,
            squircleAmount,
            squirclePower,
            shapeParams.z,
            shapeParams.w);
    }
    if (primitive == PRIMITIVE_LIQUID_BRIDGE) {
        return sd_liquid_bridge(p, halfSize, pc.uvRect.x);
    }
    if (primitive == PRIMITIVE_LIQUID_UNION) {
        return sd_liquid_union(pixel, rect, pc.uvRect, pc.effect1);
    }
    if (primitive != PRIMITIVE_RECTANGLE && useCornerRadii) {
        return sd_rounded_box_corners(p, halfSize, cornerRadii);
    }
    return sd_rounded_box(p, halfSize, radius);
}

float4 own_shape_parameters() {
    if ((pc.data.y & STYLE_MASKED_LIQUID_SHAPE_PARAMS) != 0u) return pc.color2;
    bool reserved = (pc.data.y & (STYLE_TRANSFORM_2_5D | STYLE_SHAPE_MASK)) != 0u;
    return reserved ? float4(1.0, 4.0, 0.0, 0.0) : pc.effect1;
}

float shape_sdf(float2 pixel) {
    if (primitive_type() == PRIMITIVE_CIRCULAR_PROGRESS) {
        return sd_circular_progress(pixel, pc.rect, pc.uvRect);
    }
    bool useCornerRadii = (pc.data.y & STYLE_CORNER_RADII) != 0u;
    float4 cornerRadii = useCornerRadii ? unpack_corner_radii(pc.data.z) : (float4)(pc.effect0.x);
    if (useCornerRadii && (pc.data.y & STYLE_MASKED_LIQUID_SHAPE_PARAMS) != 0u) {
        uint corners = (pc.data.z >> 20u) & 15u;
        cornerRadii = float4(float(corners & 1u), float((corners >> 1u) & 1u),
            float((corners >> 2u) & 1u), float((corners >> 3u) & 1u)) * pc.effect0.x;
    }
    bool effect1Reserved = (pc.data.y & (STYLE_TRANSFORM_2_5D | STYLE_SHAPE_MASK)) != 0u;
    float4 shapeParams = own_shape_parameters();
    return primitive_sdf(pixel, pc.rect, primitive_type(), pc.effect0.x, cornerRadii, useCornerRadii, shapeParams);
}

float primitive_bounds_padding(float4 shapeParams) {
    if (primitive_type() != PRIMITIVE_NOTCHED_SQUIRCLE) {
        return 0.0;
    }
    return notch_flare_size(max(pc.rect.zw, (float2)(1.0)), shapeParams.z, shapeParams.w) + 6.0;
}

float shape_mask_alpha(float2 pixel, float softness) {
    if ((pc.data.y & STYLE_SHAPE_MASK) == 0u) {
        return 1.0;
    }

    uint primitive = (pc.data.z >> MASK_PRIMITIVE_SHIFT) & 15u;
    float radius = float(pc.data.z & MASK_RADIUS_BITS);
    float squircleAmount = float((pc.data.z >> MASK_AMOUNT_SHIFT) & 15u) / 15.0;
    float squirclePower = 2.0 + (float((pc.data.z >> MASK_POWER_SHIFT) & 15u) / 15.0) * 3.0;
    float notchAmount = float((pc.data.z >> MASK_NOTCH_AMOUNT_SHIFT) & 15u) / 15.0;
    float notchDepth = float((pc.data.z >> MASK_NOTCH_DEPTH_SHIFT) & 255u);
    float4 maskParams = float4(squircleAmount, squirclePower, notchAmount, notchDepth);
    float sdf = primitive_sdf(pixel, pc.effect1, primitive, radius, (float4)(radius), false, maskParams);
    float inwardSoftness = max(softness, 0.75);
    if ((pc.data.y & STYLE_SHAPE_CUTOUT) != 0u) {
        return smoothstep(0.0, inwardSoftness, sdf);
    }
    if ((pc.data.y & STYLE_SHAPE_MASK_SAMPLE_COVERAGE) != 0u) {

        return sdf <= 0.0 ? 1.0 : 0.0;
    }
    return 1.0 - smoothstep(-inwardSoftness, 0.0, sdf);
}

float4 fill_color(float2 uv) {
    if ((pc.data.y & STYLE_LIQUID_CONTACT) != 0u) {
        float2 delta = (uv - pc.uvRect.xy) * pc.rect.zw;
        float r = length(delta) / max(pc.uvRect.z, 0.5);

        float feather = exp(-2.0 * r * r);
        return float4(pc.color0.rgb, pc.color0.a * feather);
    }
    if ((pc.data.y & STYLE_GRADIENT) == 0u) {
        return pc.color0;
    }

    if (primitive_type() == PRIMITIVE_LIQUID_UNION) {
        return lerp(pc.color0, pc.color1, liquid_union_gradient(uv.y, pc.uvRect, pc.effect1));
    }
    if (primitive_type() == PRIMITIVE_LIQUID_BRIDGE) {

        return lerp(pc.color0, pc.color1, clamp(uv.y, 0.0, 1.0));
    }
    if (primitive_type() == PRIMITIVE_CIRCULAR_PROGRESS) {
        float2 pixel = pc.rect.xy + clamp(uv, (float2)(0.0), (float2)(1.0)) * pc.rect.zw;
        return lerp(pc.color0, pc.color1, circular_progress_gradient_t(pixel));
    }

    float2 a = pc.uvRect.xy;
    float2 b = pc.uvRect.zw;
    if ((pc.data.y & STYLE_RADIAL_GRADIENT) != 0u) {
        float radius = max(length(b - a), 0.0001);
        float t = clamp(length(uv - a) / radius, 0.0, 1.0);
        t = smoothstep(0.0, 1.0, t);
        return lerp(pc.color0, pc.color1, t);
    }

    float2 axis = b - a;
    float denom = max(dot(axis, axis), 0.0001);
    float t = clamp(dot(uv - a, axis) / denom, 0.0, 1.0);
    return lerp(pc.color0, pc.color1, t);
}

float4 compose_shape_layers(float4 body, float bodyCoverage, float4 outline, float outlineCoverage) {
    float bodyAlpha = body.a * bodyCoverage;
    float outlineAlpha = outline.a * outlineCoverage;
    float alpha = bodyAlpha + outlineAlpha;
    if (alpha <= 0.0001) {
        return (float4)(0.0);
    }

    float3 premultiplied = body.rgb * bodyAlpha + outline.rgb * outlineAlpha;
    return float4(premultiplied / alpha, alpha);
}

float4 desktop_liquid_rim(float4 body, float2 pixel, float distance) {
    float width = glass_rim_width(min(pc.rect.z, pc.rect.w));
    if (distance < -5.0 * width) {
        return body;
    }

    uint settings = uint(-pc.effect0.y);
    float strength = float(settings & 255u) / 255.0;
    uint phase = settings >> 8u;
    const float2 dx = float2(0.5, 0.0);
    const float2 dy = float2(0.0, 0.5);
    float2 normal = float2(shape_sdf(pixel + dx) - shape_sdf(pixel - dx),
        shape_sdf(pixel + dy) - shape_sdf(pixel - dy));
    normal /= max(length(normal), 0.0001);
    float light = phase == 0u ? 1.0 : 0.7 + 0.3 * cos(
        float(phase - 1u) * TWO_PI / 255.0 + (pixel.x - pc.rect.x) / pc.rect.z * 3.14159265 + normal.y * 0.8);
    float highlight, shade;
    glass_rim_response(distance, width, normal.x, normal.y, strength, light, false, highlight, shade);
    highlight *= 2.2;
    float base = body.a * (1.0 - highlight - shade);
    float alpha = base + highlight + shade;
    return float4((body.rgb * base + highlight) / max(alpha, 0.0001), alpha);
}

float top_outline_factor_for_notch(float2 pixel, float outlineWidth, float softness) {
    bool effect1Reserved = (pc.data.y & (STYLE_TRANSFORM_2_5D | STYLE_SHAPE_MASK)) != 0u;
    float4 params = own_shape_parameters();
    if ((effect1Reserved && (pc.data.y & STYLE_MASKED_LIQUID_SHAPE_PARAMS) == 0u) ||
        primitive_type() != PRIMITIVE_NOTCHED_SQUIRCLE ||
        params.z <= 0.01 ||
        outlineWidth <= 0.001) {
        return 1.0;
    }

    float notchSuppression = smoothstep(0.04, 0.22, clamp(params.z, 0.0, 1.0));
    float topDistance = pixel.y - pc.rect.y;
    float topEdgeFactor = smoothstep(outlineWidth + softness * 0.25, outlineWidth + softness * 1.75, topDistance);
    return lerp(1.0, topEdgeFactor, notchSuppression);
}

float4 shade_shape_sample(float2 samplePoint) {
    SurfacePoint surface = surface_point_for_pixel(samplePoint);
    if (!surface.inside) {
        return (float4)(0.0);
    }

    float2 localPixel = pc.rect.xy + surface.uv * pc.rect.zw;
    float sdf = shape_sdf(localPixel);
    float softness = max(pc.effect0.z, 0.5);
    float maskAlpha = shape_mask_alpha(samplePoint, softness);
    if (maskAlpha <= 0.001) {
        return (float4)(0.0);
    }

    bool smoothEdges = (pc.data.y & STYLE_SDF_EDGES) != 0u;
    float fillAlpha = smoothEdges ? smoothstep(softness, -softness, sdf) : (sdf <= 0.0 ? 1.0 : 0.0);
    float outlineWidth = max(pc.effect0.y, 0.0);
    float innerAlpha = outlineWidth > 0.0
        ? (smoothEdges ? smoothstep(softness, -softness, sdf + outlineWidth) : (sdf + outlineWidth <= 0.0 ? 1.0 : 0.0))
        : fillAlpha;
    float outlineAlpha = max(fillAlpha - innerAlpha, 0.0);
    float bodyCoverage = outlineWidth > 0.0 ? innerAlpha : fillAlpha;
    float topOutlineFactor = top_outline_factor_for_notch(localPixel, outlineWidth, softness);
    bodyCoverage = lerp(fillAlpha, bodyCoverage, topOutlineFactor);
    outlineAlpha *= topOutlineFactor;

    float2 uv = clamp(surface.uv, (float2)(0.0), (float2)(1.0));
    float4 body = fill_color(uv);
    if ((pc.data.y & STYLE_DESKTOP_LIQUID_RIM) != 0u)
        body = desktop_liquid_rim(body, localPixel, sdf);
    float4 outline = pc.color2;
    if ((pc.data.y & STYLE_MASKED_LIQUID_SHAPE_PARAMS) != 0u)
        outline = float4(1.0, 1.0, 1.0, float((pc.data.z >> 12u) & 255u) / 255.0);
    if ((pc.data.y & STYLE_LIQUID_RIM) != 0u) {
        bodyCoverage = fillAlpha;
        outlineAlpha = 0.0;
    }
    float4 src = compose_shape_layers(body, bodyCoverage, outline, outlineAlpha);
    src.a *= maskAlpha * pc.effect0.w;
    return src.a > 0.001 ? src : (float4)(0.0);
}

void accumulate_shape_sample(float2 samplePoint, float weight, inout float3 premultiplied, inout float alpha, inout float weightSum) {
    float4 sampleColor = shade_shape_sample(samplePoint);
    premultiplied += sampleColor.rgb * sampleColor.a * weight;
    alpha += sampleColor.a * weight;
    weightSum += weight;
}

float4 resolve_accumulated_shape(float3 premultiplied, float alpha, float weightSum) {
    alpha /= max(weightSum, 0.0001);
    premultiplied /= max(weightSum, 0.0001);
    float3 rgb = alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0);
    return float4(rgb, alpha);
}

bool constant_solid_interior(float2 pixelCenter) {

    const uint varyingStyles = STYLE_GRADIENT | STYLE_RADIAL_GRADIENT | STYLE_LIQUID_CONTACT |
        STYLE_TRANSFORM_2_5D | STYLE_BLUR | STYLE_CORNER_RADII | STYLE_SHAPE_CUTOUT;
    if ((pc.data.y & varyingStyles) != 0u ||
        (primitive_type() != PRIMITIVE_RECTANGLE &&
            primitive_type() != PRIMITIVE_ROUNDED_RECTANGLE &&
            primitive_type() != PRIMITIVE_SQUIRCLE)) {
        return false;
    }

    float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
    float radius = primitive_type() == PRIMITIVE_RECTANGLE ? 0.0 :
        clamp(pc.effect0.x, 0.0, min(halfSize.x, halfSize.y));
    float softness = max(pc.effect0.z, 0.5);
    float rimInset = (pc.data.y & STYLE_DESKTOP_LIQUID_RIM) != 0u ? 7.5 : 0.0;
    float inset = radius + max(max(pc.effect0.y, 0.0), rimInset) + softness + 0.5;
    float2 distanceFromCentre = abs(pixelCenter - (pc.rect.xy + halfSize));
    if (any((distanceFromCentre >= halfSize - (float2)(inset)))) {
        return false;
    }

    if ((pc.data.y & STYLE_SHAPE_MASK) != 0u) {
        uint maskPrimitive = (pc.data.z >> MASK_PRIMITIVE_SHIFT) & 15u;
        if (maskPrimitive != PRIMITIVE_RECTANGLE &&
            maskPrimitive != PRIMITIVE_ROUNDED_RECTANGLE &&
            maskPrimitive != PRIMITIVE_SQUIRCLE) {
            return false;
        }
        float2 maskHalfSize = max(pc.effect1.zw * 0.5, (float2)(0.5));
        float maskRadius = maskPrimitive == PRIMITIVE_RECTANGLE ? 0.0 :
            clamp(float(pc.data.z & MASK_RADIUS_BITS), 0.0,
                min(maskHalfSize.x, maskHalfSize.y));
        float maskInset = maskRadius + max(softness, 0.75) + 0.5;
        float2 maskDistance = abs(pixelCenter - (pc.effect1.xy + maskHalfSize));
        if (any((maskDistance >= maskHalfSize - (float2)(maskInset)))) {
            return false;
        }
    }
    return true;
}

#if defined(VIBRANCE_DIRECTX12)
float4 resolve_shape(float2 pixelCenter, bool transformed, bool foregroundBlur) {
    bool blurred = !transformed && foregroundBlur;
    bool centreOnly = !blurred && constant_solid_interior(pixelCenter);
    float radius = clamp(pc.effect0.z, 0.0, 40.0);
    const float2 edgeOffsets[4] = { float2(-0.375, -0.125), float2(0.125, -0.375),
        float2(-0.125, 0.375), float2(0.375, 0.125) };
    const float2 blurOffsets[13] = { (float2)(0.0),
        float2(0.36, 0.0), float2(-0.36, 0.0), float2(0.0, 0.36), float2(0.0, -0.36),
        float2(0.62, 0.62), float2(-0.62, 0.62), float2(0.62, -0.62), float2(-0.62, -0.62),
        float2(0.9, 0.0), float2(-0.9, 0.0), float2(0.0, 0.9), float2(0.0, -0.9) };
    const float blurWeights[13] = { 0.18, 0.10, 0.10, 0.10, 0.10,
        0.07, 0.07, 0.07, 0.07, 0.035, 0.035, 0.035, 0.035 };

    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    int samples = blurred ? 13 : centreOnly ? 1 : 4;
    [loop] for (int index = 0; index < samples; ++index) {
        float2 offset = blurred ? blurOffsets[index] * radius :
            centreOnly ? (float2)(0.0) : edgeOffsets[index];
        float weight = blurred ? blurWeights[index] : centreOnly ? 1.0 : 0.25;
        accumulate_shape_sample(pixelCenter + offset, weight, premultiplied, alpha, weightSum);
    }
    return resolve_accumulated_shape(premultiplied, alpha, weightSum);
}
#else
float4 resolve_filtered_shape(float2 pixelCenter) {
    if (constant_solid_interior(pixelCenter)) {
        return shade_shape_sample(pixelCenter);
    }
    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;

#if defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)

    const float2 offsets[4] = { float2(-0.375, -0.125), float2(0.125, -0.375),
        float2(-0.125, 0.375), float2(0.375, 0.125) };
    [loop] for (int index = 0; index < 4; ++index) {
        accumulate_shape_sample(pixelCenter + offsets[index], 0.25,
            premultiplied, alpha, weightSum);
    }
#else
    accumulate_shape_sample(pixelCenter + float2(-0.375, -0.125), 0.25, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( 0.125, -0.375), 0.25, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(-0.125,  0.375), 0.25, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( 0.375,  0.125), 0.25, premultiplied, alpha, weightSum);
#endif

    return resolve_accumulated_shape(premultiplied, alpha, weightSum);
}

float4 resolve_transformed_shape(float2 pixelCenter) {
    return resolve_filtered_shape(pixelCenter);
}

float4 resolve_blurred_shape(float2 pixelCenter) {
    float radius = clamp(pc.effect0.z, 0.0, 40.0);
    if (radius <= 0.5) {
        return shade_shape_sample(pixelCenter);
    }

    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float nearRadius = radius * 0.36;
    float midRadius = radius * 0.62;
    float farRadius = radius * 0.9;

#if defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
    float2 offsets[13] = { (float2)(0.0),
        float2(nearRadius, 0.0), float2(-nearRadius, 0.0),
        float2(0.0, nearRadius), float2(0.0, -nearRadius),
        float2(midRadius, midRadius), float2(-midRadius, midRadius),
        float2(midRadius, -midRadius), float2(-midRadius, -midRadius),
        float2(farRadius, 0.0), float2(-farRadius, 0.0),
        float2(0.0, farRadius), float2(0.0, -farRadius) };
    const float weights[13] = { 0.18, 0.10, 0.10, 0.10, 0.10,
        0.07, 0.07, 0.07, 0.07, 0.035, 0.035, 0.035, 0.035 };
    [loop] for (int index = 0; index < 13; ++index) {
        accumulate_shape_sample(pixelCenter + offsets[index], weights[index],
            premultiplied, alpha, weightSum);
    }
#else
    accumulate_shape_sample(pixelCenter, 0.18, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( nearRadius, 0.0), 0.10, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(-nearRadius, 0.0), 0.10, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(0.0,  nearRadius), 0.10, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(0.0, -nearRadius), 0.10, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( midRadius,  midRadius), 0.07, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(-midRadius,  midRadius), 0.07, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( midRadius, -midRadius), 0.07, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(-midRadius, -midRadius), 0.07, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2( farRadius, 0.0), 0.035, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(-farRadius, 0.0), 0.035, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(0.0,  farRadius), 0.035, premultiplied, alpha, weightSum);
    accumulate_shape_sample(pixelCenter + float2(0.0, -farRadius), 0.035, premultiplied, alpha, weightSum);
#endif

    return resolve_accumulated_shape(premultiplied, alpha, weightSum);
}
#endif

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
    bool transformed = (pc.data.y & STYLE_TRANSFORM_2_5D) != 0u;
    bool effect1Reserved = (pc.data.y & (STYLE_TRANSFORM_2_5D | STYLE_SHAPE_MASK)) != 0u;
    float4 shapeParams = own_shape_parameters();
    float boundsPad = max(pc.effect0.y, 0.0) + pc.effect0.z + primitive_bounds_padding(shapeParams);
#if !defined(VIBRANCE_METAL)
#endif
    if (!transformed &&
        (p.x < pc.rect.x - boundsPad ||
        p.y < pc.rect.y - boundsPad ||
        p.x > pc.rect.x + pc.rect.z + boundsPad ||
        p.y > pc.rect.y + pc.rect.w + boundsPad)) {
        return;
    }

    bool foregroundBlur = (pc.data.y & STYLE_BLUR) != 0u && pc.effect0.z > 0.5;
#if defined(VIBRANCE_DIRECTX12)
    float4 src = resolve_shape(p, transformed, foregroundBlur);
#else
    float4 src = transformed
        ? resolve_transformed_shape(p)
        : (foregroundBlur ? resolve_blurred_shape(p) : resolve_filtered_shape(p));
#endif
    if (src.a <= 0.001) {
        return;
    }

    float4 dst = colorBuffer[pixel];
    colorBuffer[pixel] = blend_over(dst, src);
}
