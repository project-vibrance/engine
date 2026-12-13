// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#define VIBRANCE_DISPATCH_GROUPS
#include "common/bindings.hlsli"
#include "common/sdf.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"
#include "common/renderer2d_constants.hlsli"

static const uint STYLE_GRADIENT = 1u << 0;
static const uint STYLE_BLUR = 1u << 5;
static const uint STYLE_RADIAL_GRADIENT = 1u << 11;
static const uint STYLE_TRANSFORM_2_5D = 1u << 12;
static const uint STYLE_MEDIA_COLOR_ADJUST = 1u << 13;
static const uint STYLE_MEDIA_AUTO_BLACK_LIFT = 1u << 14;
static const uint STYLE_SHAPE_MASK = 1u << 15;
static const uint STYLE_MEDIA_TINT_AS_MASK = 1u << 19;
static const uint STYLE_MEDIA_PREMULTIPLIED_ALPHA = 1u << 22;
static const uint STYLE_MEDIA_SINGLE_BLUR_SAMPLE = 1u << 26;
static const uint STYLE_MEDIA_BLUR_HORIZONTAL = 1u << 27;
static const uint STYLE_MEDIA_BLUR_VERTICAL = 1u << 28;
static const uint PRIMITIVE_RECTANGLE = 1u;
static const uint PRIMITIVE_ROUNDED_RECTANGLE = 2u;
static const uint PRIMITIVE_ELLIPSE = 3u;
static const uint PRIMITIVE_SQUIRCLE = 6u;
static const uint PRIMITIVE_NOTCHED_SQUIRCLE = 7u;
static const uint PRIMITIVE_BAR_VISUALISER = 10u;
static const float AUTO_BLACK_LIFT_FLOOR = 0.038;
static const float AUTO_BLACK_LIFT_RANGE = 0.18;
static const float AUTO_BLACK_LIFT_BLEND = 0.92;

VIBRANCE_METAL_TEXTURE(2) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);
VIBRANCE_METAL_TEXTURE(0) VIBRANCE_COMBINED_SAMPLER Texture2D<float4> mediaTexture : register(t0, space1);
VIBRANCE_METAL_TEXTURE(0) VIBRANCE_COMBINED_SAMPLER SamplerState mediaTextureSampler : register(s0, space1);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("rgba16f") RWTexture2D<float4> mediaBlurBuffer : register(u8, space2);

VIBRANCE_PUSH_CONSTANT(Renderer2DConstants, pc);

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

float rounded_rect_mask(float2 p) {
    float radius = clamp(pc.effect0.x, 0.0, min(pc.rect.z, pc.rect.w) * 0.5);
    float softness = max(pc.effect0.y, 0.0);

    float2 halfSize = pc.rect.zw * 0.5;
    float2 local = p - (pc.rect.xy + halfSize);
    float2 q = abs(local) - (halfSize - (float2)(radius));
    float distanceToEdge = length(max(q, (float2)(0.0))) + min(max(q.x, q.y), 0.0) - radius;
    if (softness <= 0.001) {
        return distanceToEdge <= 0.0 ? 1.0 : 0.0;
    }
    return 1.0 - smoothstep(-softness, softness, distanceToEdge);
}

float media_primitive_mask(float2 p) {
    uint primitive = pc.data.x & 15u;
    if (primitive == PRIMITIVE_RECTANGLE) {
        return step(pc.rect.x, p.x) * step(pc.rect.y, p.y) *
            step(p.x, pc.rect.x + pc.rect.z) * step(p.y, pc.rect.y + pc.rect.w);
    }

    if (primitive == PRIMITIVE_BAR_VISUALISER) {
        float barWidth = max(pc.color2.z, 0.0);
        float gap = max(pc.color2.w, 0.0);
        float stride = barWidth + gap;
        if (barWidth <= 0.0 || stride <= 0.0) {
            return 0.0;
        }
        float localX = p.x - pc.rect.x;
        int barIndex = int(floor(localX / stride));
        if (barIndex < 0 || barIndex >= 6) {
            return 0.0;
        }
        float barLeft = float(barIndex) * stride;
        if (localX < barLeft || localX > barLeft + barWidth) {
            return 0.0;
        }
        float barHeight = barIndex < 4
            ? pc.color1[barIndex]
            : pc.color2[barIndex - 4];
        float2 barHalfSize = max(
            float2(barWidth, barHeight) * 0.5,
            (float2)(0.5));
        float2 barCenter = float2(
            pc.rect.x + barLeft + barWidth * 0.5,
            pc.rect.y + pc.rect.w * 0.5);
        float sdf = sd_rounded_box(
            p - barCenter,
            barHalfSize,
            min(barHalfSize.x, barHalfSize.y));
        return 1.0 - smoothstep(-0.75, 0.0, sdf);
    }

    float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
    float2 local = p - (pc.rect.xy + halfSize);
    float softness = max(pc.effect0.y, 0.0);
    float sdf;
    if (primitive == PRIMITIVE_ELLIPSE) {
        float2 q = local / halfSize;
        sdf = (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    } else if (primitive == PRIMITIVE_SQUIRCLE) {
        float radius = clamp(pc.effect0.x, 0.0, min(halfSize.x, halfSize.y));
        sdf = sd_squircle_box(local, halfSize, radius, 1.0, 5.0);
    } else {
        return rounded_rect_mask(p);
    }

    if (softness <= 0.001) {
        return sdf <= 0.0 ? 1.0 : 0.0;
    }
    return 1.0 - smoothstep(0.0, softness, sdf);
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

float sd_dynamic_notch(
    float2 p,
    float2 halfSize,
    float radius,
    float amount,
    float squircleAmount,
    float power,
    float depth) {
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
    float notchDepth) {
    float2 size = max(rect.zw, (float2)(1.0));
    float2 halfSize = max(size * 0.5, (float2)(0.5));
    float2 center = rect.xy + halfSize;
    float radius = clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y));
    float amount = clamp(notchAmount, 0.0, 1.0);
    if (amount <= 0.01) {
        return sd_squircle_box(pixel - center, halfSize, radius, squircleAmount, squirclePower);
    }
    return sd_dynamic_notch(pixel - center, halfSize, radius, amount, squircleAmount, squirclePower, notchDepth);
}

float4 decode_notched_mask_params() {
    uint packed = uint(max(pc.color2.z, 0.0) + 0.5);
    float squircleAmount = float(packed & 15u) / 15.0;
    float squirclePower = 2.0 + (float((packed >> 4u) & 15u) / 15.0) * 3.0;
    float notchAmount = float((packed >> 8u) & 15u) / 15.0;
    return float4(squircleAmount, squirclePower, notchAmount, pc.color2.w);
}

float inherited_shape_mask_alpha(float2 pixel) {
    if ((pc.data.y & STYLE_SHAPE_MASK) == 0u) {
        return 1.0;
    }

    uint primitive = uint(max(pc.color2.x, 0.0) + 0.5);
    float4 rect = pc.effect1;
    float2 halfSize = max(rect.zw * 0.5, (float2)(0.5));
    float2 p = pixel - (rect.xy + halfSize);
    float radius = clamp(pc.color2.y, 0.0, min(halfSize.x, halfSize.y));
    float sdf = 0.0;
    if (primitive == PRIMITIVE_ELLIPSE) {
        float2 q = p / halfSize;
        sdf = (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    } else if (primitive == PRIMITIVE_SQUIRCLE) {
        sdf = sd_squircle_box(p, halfSize, radius, pc.color2.z, pc.color2.w);
    } else if (primitive == PRIMITIVE_NOTCHED_SQUIRCLE) {
        float4 maskParams = decode_notched_mask_params();
        sdf = sd_notched_squircle(pixel, rect, radius, maskParams.x, maskParams.y, maskParams.z, maskParams.w);
    } else if (primitive == PRIMITIVE_RECTANGLE) {
        sdf = sd_rounded_box(p, halfSize, 0.0);
    } else {
        sdf = sd_rounded_box(p, halfSize, radius);
    }
    return 1.0 - smoothstep(-0.75, 0.0, sdf);
}

float gradient_t(float2 localUv) {
    float2 a = pc.color2.xy;
    float2 b = pc.color2.zw;
    if ((pc.data.y & STYLE_RADIAL_GRADIENT) != 0u) {
        float radius = max(length(b - a), 0.0001);
        return clamp(length(localUv - a) / radius, 0.0, 1.0);
    }

    float2 axis = b - a;
    float denom = max(dot(axis, axis), 0.0001);
    return clamp(dot(localUv - a, axis) / denom, 0.0, 1.0);
}

float3 media_tint_rgb(float2 localUv) {
    if ((pc.data.y & STYLE_GRADIENT) == 0u) {
        return pc.color0.rgb;
    }

    return lerp(pc.color0.rgb, pc.color1.rgb, gradient_t(localUv));
}

float media_alpha_mask(float2 localUv) {
    if ((pc.data.y & STYLE_GRADIENT) == 0u) {
        return pc.color0.a;
    }

    return lerp(pc.color0.a, pc.color1.a, gradient_t(localUv));
}

bool media_premultiplied_alpha() {
    return (pc.data.y & STYLE_MEDIA_PREMULTIPLIED_ALPHA) != 0u;
}

int media_mip_levels()
{
    uint2 size;
    uint levels;
    mediaTexture.GetDimensions(0u, size.x, size.y, levels);
    return (int)levels;
}

float2 media_mip_size(uint level)
{
    uint2 size;
    uint levels;
    mediaTexture.GetDimensions(level, size.x, size.y, levels);
    return (float2)size;
}

float media_texture_lod() {
    float2 sourceSize = media_mip_size(0u);
    float2 visibleSourceSize =
        abs(pc.uvRect.zw - pc.uvRect.xy) * sourceSize;
    float2 texelsPerScreenPixel =
        visibleSourceSize / max(pc.rect.zw, (float2)(1.0));
    float footprint = max(
        texelsPerScreenPixel.x,
        texelsPerScreenPixel.y);
    float maximumLod = float(max(media_mip_levels() - 1, 0));
    return clamp(log2(max(footprint, 1.0)), 0.0, maximumLod);
}

float4 sample_media_texture_linear(float2 uv) {

    return mediaTexture.SampleLevel(mediaTextureSampler, uv, media_texture_lod());
}

float4 catmull_rom_weights(float fraction) {
    float f2 = fraction * fraction;
    float f3 = f2 * fraction;
    return float4(
        -0.5 * fraction + f2 - 0.5 * f3,
        1.0 - 2.5 * f2 + 1.5 * f3,
        0.5 * fraction + 2.0 * f2 - 1.5 * f3,
        -0.5 * f2 + 0.5 * f3);
}

float4 sample_media_texture_cubic_level(float2 uv, int lodLevel) {
    float2 sourceSize = media_mip_size(lodLevel);
    float2 inverseSize = 1.0 / max(sourceSize, (float2)(1.0));
    float2 samplePosition = clamp(uv, (float2)(0.0), (float2)(1.0)) * sourceSize;
    float2 texel1 = floor(samplePosition - (float2)(0.5)) + (float2)(0.5);
    float2 fraction = samplePosition - texel1;
    float4 weightsX = catmull_rom_weights(fraction.x);
    float4 weightsY = catmull_rom_weights(fraction.y);

    float2 centreWeights = float2(
        max(weightsX.y + weightsX.z, 0.0001),
        max(weightsY.y + weightsY.z, 0.0001));
    float2 centreOffset = float2(
        weightsX.z / centreWeights.x,
        weightsY.z / centreWeights.y);
    float3 sampleX = float3(
        texel1.x - 1.0,
        texel1.x + centreOffset.x,
        texel1.x + 2.0);
    float3 sampleY = float3(
        texel1.y - 1.0,
        texel1.y + centreOffset.y,
        texel1.y + 2.0);
    float3 combinedX = float3(weightsX.x, centreWeights.x, weightsX.w);
    float3 combinedY = float3(weightsY.x, centreWeights.y, weightsY.w);
    float2 minimumUv = inverseSize * 0.5;
    float2 maximumUv = (float2)(1.0) - minimumUv;

    float4 result = (float4)(0.0);
#if defined(VIBRANCE_NVIDIA_MEDIA_SAMPLE_LOOPS) || defined(VIBRANCE_DIRECTX12)
    [loop]
#endif
    for (int y = 0; y < 3; ++y) {
#if defined(VIBRANCE_NVIDIA_MEDIA_SAMPLE_LOOPS) || defined(VIBRANCE_DIRECTX12)
        [loop]
#endif
        for (int x = 0; x < 3; ++x) {
            float2 sampleUv = clamp(
                float2(sampleX[x], sampleY[y]) * inverseSize,
                minimumUv,
                maximumUv);
            result += mediaTexture.SampleLevel(mediaTextureSampler, sampleUv, float(lodLevel)) * combinedX[x] * combinedY[y];
        }
    }
    return clamp(result, (float4)(0.0), (float4)(1.0));
}

float4 sample_media_texture(float2 uv) {
    float lod = media_texture_lod();
    int lowerLod = int(floor(lod));
    int upperLod = min(
        lowerLod + 1,
        max(media_mip_levels() - 1, 0));
    float4 lower = sample_media_texture_cubic_level(uv, lowerLod);
    if (upperLod == lowerLod) {
        return lower;
    }
    float4 upper = sample_media_texture_cubic_level(uv, upperLod);
    return lerp(lower, upper, frac(lod));
}

float4 sample_media(float2 uv) {
    if ((pc.data.y & STYLE_BLUR) == 0u || pc.effect0.z <= 0.001) {
        return sample_media_texture(uv);
    }

    int radius = clamp(int(round(pc.effect0.z)), 0, 32);
    if (radius <= 0) {
        return sample_media_texture(uv);
    }

    int stepSize = max(1, radius / 6);
    float sigma = max(float(radius) * 0.5, 1.0);
    float2 uvPerScreenPixel = abs(pc.uvRect.zw - pc.uvRect.xy) / max(pc.rect.zw, (float2)(1.0));
    float2 uvMin = min(pc.uvRect.xy, pc.uvRect.zw);
    float2 uvMax = max(pc.uvRect.xy, pc.uvRect.zw);
    bool premultiplied = media_premultiplied_alpha();

    float3 weightedRgb = (float3)(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;

    float axisWeights[65];
    int tapCount = 0;
    for (int offset = -radius; offset <= radius; offset += stepSize) {
        axisWeights[tapCount] = exp(
            -(float(offset * offset)) / (2.0 * sigma * sigma));
        ++tapCount;
    }
    for (int yIndex = 0; yIndex < tapCount; ++yIndex) {
        int y = -radius + yIndex * stepSize;
        for (int xIndex = 0; xIndex < tapCount; ++xIndex) {
            int x = -radius + xIndex * stepSize;
            float2 offset = float2(float(x), float(y));
            float weight = axisWeights[xIndex] * axisWeights[yIndex];
            float2 sampleUv = clamp(uv + offset * uvPerScreenPixel, uvMin, uvMax);

            float4 sampleColor = sample_media_texture_linear(sampleUv);
            weightedRgb += (premultiplied ? sampleColor.rgb : sampleColor.rgb * sampleColor.a) * weight;
            weightedAlpha += sampleColor.a * weight;
            weightSum += weight;
        }
    }

    float alpha = weightedAlpha / max(weightSum, 0.0001);
    float3 rgb = premultiplied
        ? weightedRgb / max(weightSum, 0.0001)
        : (weightedAlpha > 0.0001 ? weightedRgb / weightedAlpha : (float3)(0.0));
    return float4(rgb, alpha);
}

float4 sample_media_blur_horizontal(float2 samplePoint) {
    int radius = clamp(int(round(pc.effect0.z)), 0, 32);
    int stepSize = max(1, radius / 6);
    float sigma = max(float(radius) * 0.5, 1.0);
    float2 localUv = clamp(
        (samplePoint - pc.rect.xy) / max(pc.rect.zw, (float2)(1.0)),
        (float2)(0.0),
        (float2)(1.0));
    float2 uv = lerp(pc.uvRect.xy, pc.uvRect.zw, localUv);
    float2 uvPerScreenPixel =
        abs(pc.uvRect.zw - pc.uvRect.xy) / max(pc.rect.zw, (float2)(1.0));
    float2 uvMin = min(pc.uvRect.xy, pc.uvRect.zw);
    float2 uvMax = max(pc.uvRect.xy, pc.uvRect.zw);
    bool premultiplied = media_premultiplied_alpha();

    float3 weightedRgb = (float3)(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;
    for (int x = -radius; x <= radius; x += stepSize) {
        float weight = exp(
            -(float(x * x)) / (2.0 * sigma * sigma));
        float2 sampleUv = clamp(
            uv + float2(float(x), 0.0) * uvPerScreenPixel,
            uvMin,
            uvMax);
        float4 sampleColor = sample_media_texture_linear(sampleUv);
        weightedRgb +=
            (premultiplied ? sampleColor.rgb :
                sampleColor.rgb * sampleColor.a) * weight;
        weightedAlpha += sampleColor.a * weight;
        weightSum += weight;
    }
    return float4(
        weightedRgb / max(weightSum, 0.0001),
        weightedAlpha / max(weightSum, 0.0001));
}

float4 sample_media_blur_vertical(float2 samplePoint) {
    int radius = clamp(int(round(pc.effect0.z)), 0, 32);
    int stepSize = max(1, radius / 6);
    float sigma = max(float(radius) * 0.5, 1.0);
    #if defined(VIBRANCE_DIRECTX12)
    VIBRANCE_IMAGE_SIZE(colorBuffer, sourceSize);
#else
    VIBRANCE_IMAGE_SIZE(mediaBlurBuffer, sourceSize);
#endif
    int2 centerPixel = (int2)(floor(samplePoint));
    bool premultiplied = media_premultiplied_alpha();

    float3 weightedRgb = (float3)(0.0);
    float weightedAlpha = 0.0;
    float weightSum = 0.0;
    for (int y = -radius; y <= radius; y += stepSize) {
        float weight = exp(
            -(float(y * y)) / (2.0 * sigma * sigma));
        int2 sourcePixel = clamp(
            centerPixel + int2(0, y),
            (int2)(0),
            sourceSize - (int2)(1));
        float4 sampleColor = mediaBlurBuffer[sourcePixel];
        weightedRgb += sampleColor.rgb * weight;
        weightedAlpha += sampleColor.a * weight;
        weightSum += weight;
    }

    float alpha = weightedAlpha / max(weightSum, 0.0001);
    float3 rgb = premultiplied
        ? weightedRgb / max(weightSum, 0.0001)
        : (weightedAlpha > 0.0001 ?
            weightedRgb / weightedAlpha : (float3)(0.0));
    return float4(rgb, alpha);
}

float4 unpremultiply_media(float4 src) {
    if (!media_premultiplied_alpha()) {
        return src;
    }
    src.rgb = src.a > 0.0001 ? src.rgb / src.a : (float3)(0.0);
    return src;
}

float unpack_unorm8(uint packed, uint shift) {
    return float((packed >> shift) & 255u) / 255.0;
}

float unpack_range8(uint packed, uint shift, float minValue, float maxValue) {
    return lerp(minValue, maxValue, unpack_unorm8(packed, shift));
}

float3 apply_media_color_adjustment(float3 rgb) {
    if ((pc.data.y & STYLE_MEDIA_COLOR_ADJUST) == 0u) {
        return rgb;
    }

    uint packed = pc.data.z;
    float brightness = unpack_range8(packed, 0u, -1.0, 1.0);
    float contrast = unpack_range8(packed, 8u, 0.0, 4.0);
    float exposure = unpack_range8(packed, 16u, -4.0, 4.0);
    float invertAmount = unpack_unorm8(packed, 24u);

    float3 adjusted = rgb * exp2(exposure);
    adjusted = (adjusted - (float3)(0.5)) * contrast + (float3)(0.5);
    adjusted += (float3)(brightness);
    adjusted = lerp(adjusted, (float3)(1.0) - adjusted, invertAmount);
    return clamp(adjusted, (float3)(0.0), (float3)(1.0));
}

float media_black_background_factor() {
    return (pc.data.y & STYLE_MEDIA_AUTO_BLACK_LIFT) != 0u ? 1.0 : 0.0;
}

float3 apply_media_auto_black_lift(float3 rgb, float alpha, float backgroundFactor) {
    if (backgroundFactor <= 0.001) {
        return rgb;
    }
    float alphaWeight = smoothstep(0.05, 0.35, alpha);
    float strength = backgroundFactor * alphaWeight;
    if (strength <= 0.001) {
        return rgb;
    }

    float luminance = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    float blackWeight = 1.0 - smoothstep(AUTO_BLACK_LIFT_FLOOR, AUTO_BLACK_LIFT_RANGE, luminance);
    float3 raisedBlack = max(rgb, (float3)(AUTO_BLACK_LIFT_FLOOR));

    float3 balanced = lerp(rgb, raisedBlack, blackWeight * AUTO_BLACK_LIFT_BLEND);
    return clamp(lerp(rgb, balanced, strength), (float3)(0.0), (float3)(1.0));
}

float4 shade_media_surface(
    SurfacePoint surface,
    float2 samplePoint,
    float backgroundFactor) {
    if (!surface.inside) {
        return (float4)(0.0);
    }

    float2 localUv = clamp(surface.uv, (float2)(0.0), (float2)(1.0));
    float2 uv = lerp(pc.uvRect.xy, pc.uvRect.zw, localUv);
    float4 filtered = (pc.data.y & STYLE_MEDIA_BLUR_VERTICAL) != 0u
        ? sample_media_blur_vertical(pc.rect.xy + localUv * pc.rect.zw)
        : sample_media(uv);
    float4 src = unpremultiply_media(filtered);
    float3 tintRgb = media_tint_rgb(localUv);
    if ((pc.data.y & STYLE_MEDIA_TINT_AS_MASK) != 0u) {
        src.rgb = tintRgb;
    } else {
        src.rgb *= tintRgb;
    }
    src.rgb = apply_media_color_adjustment(src.rgb);
    src.rgb = apply_media_auto_black_lift(src.rgb, src.a, backgroundFactor);
    src.a *= media_alpha_mask(localUv) * pc.effect0.w;
    return src.a > 0.001 ? src : (float4)(0.0);
}

float media_geometry_coverage(SurfacePoint surface, float2 samplePoint) {
    if (!surface.inside) {
        return 0.0;
    }

    return media_primitive_mask(pc.rect.xy + surface.uv * pc.rect.zw) *
        inherited_shape_mask_alpha(samplePoint);
}

float4 shade_media_sample(float2 samplePoint, float backgroundFactor) {
    SurfacePoint surface = surface_point_for_pixel(samplePoint);
    float coverage = media_geometry_coverage(surface, samplePoint);
    if (coverage <= 0.0) {
        return (float4)(0.0);
    }
    float4 src = shade_media_surface(surface, samplePoint, backgroundFactor);
    src.a *= coverage;
    return src.a > 0.001 ? src : (float4)(0.0);
}

void accumulate_media_sample(
    float2 samplePoint,
    float weight,
    float backgroundFactor,
    inout float3 premultiplied,
    inout float alpha,
    inout float weightSum) {
    float4 sampleColor = shade_media_sample(samplePoint, backgroundFactor);
    premultiplied += sampleColor.rgb * sampleColor.a * weight;
    alpha += sampleColor.a * weight;
    weightSum += weight;
}

float4 resolve_accumulated_media(float3 premultiplied, float alpha, float weightSum) {
    alpha /= max(weightSum, 0.0001);
    premultiplied /= max(weightSum, 0.0001);
    float3 rgb = alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0);
    return float4(rgb, alpha);
}

float4 resolve_filtered_media(float2 pixelCenter, float backgroundFactor) {
    if ((pc.data.y & STYLE_MEDIA_SINGLE_BLUR_SAMPLE) != 0u &&
        (pc.data.y & STYLE_BLUR) != 0u) {
        const float2 offsets[4] = {
            float2(-0.375, -0.125),
            float2( 0.125, -0.375),
            float2(-0.125,  0.375),
            float2( 0.375,  0.125)};
        float coverage = 0.0;
#if defined(VIBRANCE_NVIDIA_MEDIA_SAMPLE_LOOPS) || defined(VIBRANCE_DIRECTX12)
        [loop]
#endif
        for (int index = 0; index < 4; ++index) {
            float2 samplePoint = pixelCenter + offsets[index];
            SurfacePoint surface = surface_point_for_pixel(samplePoint);
            coverage += media_geometry_coverage(surface, samplePoint);
        }
        if (coverage <= 0.0) {
            return (float4)(0.0);
        }

        SurfacePoint centerSurface = surface_point_for_pixel(pixelCenter);
        float4 src = shade_media_surface(
            centerSurface,
            pixelCenter,
            backgroundFactor);
        if (src.a <= 0.001) {
            return (float4)(0.0);
        }
        src.a *= coverage * 0.25;
        return src.a > 0.001 ? src : (float4)(0.0);
    }

    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;

#if defined(VIBRANCE_NVIDIA_MEDIA_SAMPLE_LOOPS) || defined(VIBRANCE_DIRECTX12)

    const float2 offsets[4] = { float2(-0.375, -0.125), float2(0.125, -0.375),
        float2(-0.125, 0.375), float2(0.375, 0.125) };
    [loop] for (int index = 0; index < 4; ++index) {
        accumulate_media_sample(pixelCenter + offsets[index], 0.25,
            backgroundFactor, premultiplied, alpha, weightSum);
    }
#else
    accumulate_media_sample(pixelCenter + float2(-0.375, -0.125), 0.25, backgroundFactor, premultiplied, alpha, weightSum);
    accumulate_media_sample(pixelCenter + float2( 0.125, -0.375), 0.25, backgroundFactor, premultiplied, alpha, weightSum);
    accumulate_media_sample(pixelCenter + float2(-0.125,  0.375), 0.25, backgroundFactor, premultiplied, alpha, weightSum);
    accumulate_media_sample(pixelCenter + float2( 0.375,  0.125), 0.25, backgroundFactor, premultiplied, alpha, weightSum);
#endif

    return resolve_accumulated_media(premultiplied, alpha, weightSum);
}

float4 resolve_transformed_media(float2 pixelCenter, float backgroundFactor) {
#if defined(VIBRANCE_NVIDIA_MEDIA_SAMPLE_LOOPS) || defined(VIBRANCE_DIRECTX12)
    const float2 offsets[4] = { float2(-0.375, -0.125), float2(0.125, -0.375),
        float2(-0.125, 0.375), float2(0.375, 0.125) };
    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    [loop] for (int index = 0; index < 4; ++index) {
        float4 sampleColor = shade_media_sample(pixelCenter + offsets[index], backgroundFactor);
        premultiplied += sampleColor.rgb * sampleColor.a;
        alpha += sampleColor.a;
    }
#else
    float4 s0 = shade_media_sample(pixelCenter + float2(-0.375, -0.125), backgroundFactor);
    float4 s1 = shade_media_sample(pixelCenter + float2( 0.125, -0.375), backgroundFactor);
    float4 s2 = shade_media_sample(pixelCenter + float2(-0.125,  0.375), backgroundFactor);
    float4 s3 = shade_media_sample(pixelCenter + float2( 0.375,  0.125), backgroundFactor);

    float3 premultiplied =
        s0.rgb * s0.a +
        s1.rgb * s1.a +
        s2.rgb * s2.a +
        s3.rgb * s3.a;
    float alpha = s0.a + s1.a + s2.a + s3.a;
#endif
    premultiplied *= 0.25;
    alpha *= 0.25;

    float3 rgb = alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0);
    return float4(rgb, alpha);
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
    if ((pc.data.y & STYLE_MEDIA_BLUR_HORIZONTAL) != 0u) {
        mediaBlurBuffer[pixel] = sample_media_blur_horizontal(p);
        return;
    }

    bool transformed = (pc.data.y & STYLE_TRANSFORM_2_5D) != 0u;
    float samplePad = 1.0;
    if (!transformed &&
        (p.x < pc.rect.x - samplePad || p.y < pc.rect.y - samplePad ||
        p.x > pc.rect.x + pc.rect.z + samplePad || p.y > pc.rect.y + pc.rect.w + samplePad)) {
        return;
    }

    float backgroundFactor = media_black_background_factor();
    float4 src = transformed
        ? resolve_transformed_media(p, backgroundFactor)
        : resolve_filtered_media(p, backgroundFactor);
    if (src.a <= 0.001) {
        return;
    }

    float4 dst = colorBuffer[pixel];
    colorBuffer[pixel] = blend_over(dst, src);
}
