// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#define VIBRANCE_DISPATCH_GROUPS
#include "common/bindings.hlsli"
#include "common/sdf.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"
#include "common/renderer2d_constants.hlsli"
#include "common/liquid_optics.hlsli"
#include "common/gaussian_blur.hlsli"

static const uint STYLE_GRADIENT = 1u << 0;
static const uint STYLE_LIQUID_STATIC_RIM = 1u << 13;
static const uint STYLE_SHAPE_MASK_SAMPLE_COVERAGE = 1u << 14;
static const uint STYLE_CLEAR = 1u << 7;
static const uint STYLE_BLUR_COMPOSITE = 1u << 9;
static const uint STYLE_RADIAL_GRADIENT = 1u << 11;
static const uint STYLE_SHAPE_MASK = 1u << 15;
static const uint STYLE_SHAPE_CUTOUT = 1u << 29;
static const uint STYLE_BLUR_HORIZONTAL = 1u << 17;
static const uint STYLE_BLUR_VERTICAL = 1u << 18;
static const uint STYLE_BLUR_FOLLOWS_FILL_ALPHA = 1u << 20;
static const uint STYLE_BLUR_INHERITED_SHAPE_MASK = 1u << 21;
static const uint STYLE_LIQUID_GLASS = 1u << 22;
static const uint STYLE_LIQUID_PAINTED_SURFACE = 1u << 19;
static const uint STYLE_LIQUID_SLIDER_LENS = 1u << 10;
static const uint STYLE_LIQUID_COMPACT_LENS = 1u << 27;
static const uint STYLE_LIQUID_PRESERVE_BACKDROP_COLOUR = 1u << 28;
static const uint STYLE_BLUR_PRESERVE_SOURCE_ALPHA = 1u << 25;
static const uint BLUR_USE_STATIC_BACKDROP = 1u << 31;
static const uint BLUR_USE_EXTERNAL_BACKDROP = 1u << 30;
static const uint LIQUID_USE_PARENT_CAP = 1u << 29;
static const uint STYLE_BLUR_FOREGROUND_GROUP_SOURCE = 1u << 26;
static const uint STYLE_BLUR_CLAMP_TO_CLIP = 1u << 24;
static const uint PASS_INDEX_MASK = 65535u;
static const uint PRIMITIVE_RECTANGLE = 1u;
static const uint PRIMITIVE_ROUNDED_RECTANGLE = 2u;
static const uint PRIMITIVE_ELLIPSE = 3u;
static const uint PRIMITIVE_SQUIRCLE = 6u;
static const uint PRIMITIVE_NOTCHED_SQUIRCLE = 7u;
static const uint PRIMITIVE_LIQUID_UNION = 11u;

VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> sceneColorBuffer : register(u1, space0);
VIBRANCE_METAL_TEXTURE(3) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> tempSurface : register(u0, space1);
VIBRANCE_METAL_TEXTURE(4) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> uiBlurSurface : register(u2, space1);
VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiStaticSurface : register(u4, space1);
VIBRANCE_METAL_TEXTURE(2) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> uiExternalBackdropSurface : register(u6, space1);

VIBRANCE_PUSH_CONSTANT(Renderer2DConstants, pc);

int2 dispatch_origin() {
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> 16u) & 65535u));
}

float gradient_t(float2 localUv) {
    float2 start = (pc.data.y & STYLE_BLUR_INHERITED_SHAPE_MASK) != 0u ? pc.uvRect.xy : pc.color2.xy;
    float2 end = (pc.data.y & STYLE_BLUR_INHERITED_SHAPE_MASK) != 0u ? pc.uvRect.zw : pc.color2.zw;
    float2 axis = end - start;
    float len2 = dot(axis, axis);
    if (len2 <= 0.0001) {
        return 0.0;
    }

    if ((pc.data.y & STYLE_RADIAL_GRADIENT) != 0u) {
        return clamp(length(localUv - start) / sqrt(len2), 0.0, 1.0);
    }

    return clamp(dot(localUv - start, axis) / len2, 0.0, 1.0);
}

float blur_gradient_alpha_factor(float2 pixel) {
    if ((pc.data.y & STYLE_GRADIENT) == 0u) {
        return 1.0;
    }

    float2 localUv = (pixel - pc.rect.xy) / max(pc.rect.zw, (float2)(1.0));
    float alpha = lerp(pc.color0.a, pc.color1.a, gradient_t(localUv));
    if ((pc.data.y & STYLE_BLUR_FOLLOWS_FILL_ALPHA) != 0u) {
        return clamp(alpha, 0.0, 1.0);
    }

    float maxAlpha = max(max(pc.color0.a, pc.color1.a), 0.0001);
    return clamp(alpha / maxAlpha, 0.0, 1.0);
}

float4 source_color(int2 pixel) {
    float4 source = sceneColorBuffer[pixel];
    if ((pc.data.z & BLUR_USE_STATIC_BACKDROP) != 0u) {
        source = blend_over(uiStaticSurface[pixel], source);
    }

    if ((pc.data.z & BLUR_USE_EXTERNAL_BACKDROP) != 0u) {
        source = blend_over(uiExternalBackdropSurface[pixel], source);
    }

    if ((pc.data.y & STYLE_LIQUID_GLASS) != 0u &&
        (pc.data.z & LIQUID_USE_PARENT_CAP) != 0u) {
        float2 p = (float2)(pixel) + (float2)(0.5);
        if (all((p >= pc.color0.xy)) &&
            all((p <= pc.color0.xy + pc.color0.zw))) {
            float y = (p.y - pc.color0.y) / max(pc.color0.w, 1.0);
            float t = clamp((y - pc.color1.z) / max(pc.color1.w - pc.color1.z, 0.0001), 0.0, 1.0);
            float alpha = clamp(lerp(pc.color1.x, pc.color1.y, t), 0.0, 1.0);
            float3 capColour = float3((pc.data.x >> 8u) & 255u,
                (pc.data.x >> 16u) & 255u, (pc.data.x >> 24u) & 255u) / 255.0;
            source = blend_over(float4(capColour, alpha), source);
        }
    }

    return source;
}

float sd_notched_squircle(
    float2 pixel,
    float4 rect,
    float cornerRadius,
    float squircleAmount,
    float squirclePower,
    float notchAmount,
    float notchDepthOverride);

float4 decode_notched_mask_params() {
    uint packed = uint(max(pc.color2.z, 0.0) + 0.5);
    float squircleAmount = float(packed & 15u) / 15.0;
    float squirclePower = 2.0 + (float((packed >> 4u) & 15u) / 15.0) * 3.0;
    float notchAmount = float((packed >> 8u) & 15u) / 15.0;
    return float4(squircleAmount, squirclePower, notchAmount, pc.color2.w);
}

float inherited_shape_mask(float2 pixel) {
    if ((pc.data.y & STYLE_BLUR_INHERITED_SHAPE_MASK) == 0u) {
        return 1.0;
    }

    uint primitive = uint(max(pc.color2.x, 0.0) + 0.5);
    float2 halfSize = max(pc.effect1.zw * 0.5, (float2)(0.5));
    float2 center = pc.effect1.xy + halfSize;
    float2 p = pixel - center;

    float sdf = sd_box(p, halfSize);
    if (primitive == PRIMITIVE_ELLIPSE) {
        float2 q = p / halfSize;
        sdf = (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    } else if (primitive == PRIMITIVE_SQUIRCLE) {
        float radius = clamp(pc.color2.y, 0.0, min(halfSize.x, halfSize.y));
        sdf = sd_squircle_box(p, halfSize, radius, pc.color2.z, pc.color2.w);
    } else if (primitive == PRIMITIVE_NOTCHED_SQUIRCLE) {
        float radius = clamp(pc.color2.y, 0.0, min(halfSize.x, halfSize.y));
        float4 maskParams = decode_notched_mask_params();
        sdf = sd_notched_squircle(pixel, pc.effect1, radius, maskParams.x, maskParams.y, maskParams.z, maskParams.w);
    } else if (primitive == PRIMITIVE_ROUNDED_RECTANGLE) {
        float radius = clamp(pc.color2.y, 0.0, min(halfSize.x, halfSize.y));
        sdf = sd_rounded_box(p, halfSize, radius);
    }

    if ((pc.data.y & STYLE_SHAPE_CUTOUT) != 0u) {
        return smoothstep(0.0, 1.0, sdf);
    }
    if ((pc.data.y & STYLE_SHAPE_MASK_SAMPLE_COVERAGE) != 0u) {

        return sdf <= 0.0 ? 1.0 : 0.0;
    }
    return smoothstep(1.0, -1.0, sdf);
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
        return sd_squircle_box(
            pixel - center,
            halfSize,
            clamp(cornerRadius, 0.0, min(halfSize.x, halfSize.y)),
            squircleAmount,
            squirclePower);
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

#include "common/liquid_union.hlsli"

float shape_sdf(float2 pixel) {
    if ((pc.data.x & 255u) == PRIMITIVE_LIQUID_UNION) {
        return sd_liquid_union(pixel, pc.rect, pc.uvRect, pc.effect1);
    }
    if ((pc.data.y & STYLE_BLUR_INHERITED_SHAPE_MASK) != 0u &&
        (pc.data.y & STYLE_LIQUID_GLASS) == 0u) {
        float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
        float2 center = pc.rect.xy + halfSize;
        return sd_box(pixel - center, halfSize);
    }

    float2 halfSize = max(pc.rect.zw * 0.5, (float2)(0.5));
    float2 center = pc.rect.xy + halfSize;
    float2 p = pixel - center;

    if ((pc.data.x & 255u) == PRIMITIVE_ELLIPSE) {
        float2 q = p / halfSize;
        return (length(q) - 1.0) * min(halfSize.x, halfSize.y);
    }

    float radius = (pc.data.x & 255u) == PRIMITIVE_RECTANGLE ? 0.0 :
        clamp((pc.data.y & STYLE_LIQUID_GLASS) != 0u ? pc.effect0.y : pc.effect1.x,
            0.0, min(halfSize.x, halfSize.y));
    float squircleAmount = clamp(pc.uvRect.x, 0.0, 1.0);
    float squirclePower = clamp(pc.uvRect.y <= 0.001 ? 4.0 : pc.uvRect.y, 2.0, 5.0);
    if ((pc.data.x & 255u) == PRIMITIVE_SQUIRCLE) {
        return sd_squircle_box(p, halfSize, radius, squircleAmount, squirclePower);
    }
    if ((pc.data.x & 255u) == PRIMITIVE_NOTCHED_SQUIRCLE) {
        return sd_notched_squircle(
            pixel,
            pc.rect,
            radius,
            squircleAmount,
            squirclePower,
            pc.uvRect.z,
            pc.uvRect.w);
    }
    return sd_rounded_box(p, halfSize, radius);
}

float3 liquid_lens_shape(float2 pixel) {
    return (pc.data.x & 255u) == PRIMITIVE_LIQUID_UNION ?
        liquid_union_lens(pixel, pc.rect, pc.uvRect, pc.effect1) : float3(pc.rect.zw, pc.effect0.y);
}

float liquid_short_side() {
    if ((pc.data.x & 255u) != PRIMITIVE_LIQUID_UNION) return min(pc.rect.z, pc.rect.w);
    return max(min(pc.uvRect.z * pc.rect.z, pc.uvRect.w * pc.rect.w),
        min(liquid_union_width(pc.effect1.z) * pc.rect.z, pc.effect1.w * pc.rect.w));
}

float shape_softness() {
    return (pc.data.y & STYLE_BLUR_INHERITED_SHAPE_MASK) != 0u ? 0.75 : max(pc.effect1.y, 0.75);
}

float shape_feather() {
    return (pc.data.y & (STYLE_BLUR_INHERITED_SHAPE_MASK | STYLE_LIQUID_GLASS)) != 0u ?
        0.0 : max(pc.effect1.z, 0.0);
}

float shape_mask(float2 pixel) {
    float featherRadius = shape_feather();
    if (featherRadius > 0.001) {
        return 1.0 - smoothstep(0.0, featherRadius, shape_sdf(pixel));
    }

    float softness = shape_softness();
    return smoothstep(softness, -softness, shape_sdf(pixel));
}

float primitive_bounds_padding() {
    if ((pc.data.x & 255u) != PRIMITIVE_NOTCHED_SQUIRCLE) {
        return 0.0;
    }
    return notch_flare_size(max(pc.rect.zw, (float2)(1.0)), pc.uvRect.z, pc.uvRect.w) + 6.0;
}

uint blur_pass_index() {
    return (pc.data.y & STYLE_LIQUID_GLASS) != 0u ? 0u : pc.data.z & PASS_INDEX_MASK;
}

float2 blur_primary_axis(uint passIndex) {
    uint mode = passIndex % 3u;
    if (mode == 1u) {
        return normalize(float2(1.0, 1.0));
    }
    if (mode == 2u) {
        return normalize(float2(1.0, -1.0));
    }
    return float2(1.0, 0.0);
}

float2 blur_axis(uint passIndex, bool perpendicular) {
    float2 axis = blur_primary_axis(passIndex);
    return perpendicular ? float2(-axis.y, axis.x) : axis;
}

float4 blur_input_color(int2 pixel, bool readScratch) {
    if ((pc.data.y & STYLE_BLUR_FOREGROUND_GROUP_SOURCE) != 0u) {
        int2 start = (int2)(pc.rect.xy);
        int2 end = (int2)(pc.rect.xy + pc.rect.zw);
        if (pixel.y < start.y || pixel.y >= end.y ||
            (!readScratch && (pixel.x < start.x || pixel.x >= end.x))) {
            return (float4)(0.0);
        }
    }
    return readScratch ? tempSurface[pixel] : source_color(pixel);
}

float4 blur_input_color_at(float2 coord, bool readScratch) {
    VIBRANCE_IMAGE_SIZE(uiBlurSurface, screenSize);
    float2 clamped = clamp(coord, (float2)(0.0), (float2)(screenSize - (int2)(1)));
    if ((pc.data.y & STYLE_BLUR_CLAMP_TO_CLIP) != 0u) {

        float2 lo = clamp(ceil(pc.uvRect.xy), (float2)(0.0), (float2)(screenSize - (int2)(1)));
        float2 hi = clamp(floor(pc.uvRect.xy + pc.uvRect.zw) - (float2)(1.0),
            lo, (float2)(screenSize - (int2)(1)));
        clamped = clamp(clamped, lo, hi);
    }
    int2 p0 = (int2)(floor(clamped));
    int2 p1 = min(p0 + (int2)(1), screenSize - (int2)(1));
    float2 f = frac(clamped);

    float4 c00 = blur_input_color(p0, readScratch);

    if (f.x == 0.0) {
        if (f.y == 0.0)
            return c00;
        return lerp(c00, blur_input_color(int2(p0.x, p1.y), readScratch), f.y);
    }
    float4 c10 = blur_input_color(int2(p1.x, p0.y), readScratch);
    if (f.y == 0.0)
        return lerp(c00, c10, f.x);
    float4 c01 = blur_input_color(int2(p0.x, p1.y), readScratch);
    float4 c11 = blur_input_color(p1, readScratch);
    return lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);
}

float4 sample_axis_blur_at(float2 pixelCoord, float2 axis, float radius, bool readScratch) {
    if (radius <= 0.5) {
        return blur_input_color_at(pixelCoord, readScratch);
    }

    const bool highQualityForeground =
        (pc.data.y & STYLE_BLUR_FOREGROUND_GROUP_SOURCE) != 0u;
    const int activeSampleCount = highQualityForeground ? 41 : glassBlurSamples;

    float3 weightedRgb = (float3)(0.0);
    float alphaSum = 0.0;
    float weightSum = 0.0;
    for (int i = 0; i < activeSampleCount; ++i) {
        float offset = highQualityForeground ? glassForegroundBlurOffsets[i] : glassBlurOffsets[i];
        float sampleWeight = highQualityForeground ? glassForegroundBlurWeights[i] : glassBlurWeights[i];
        float2 sampleCoord = pixelCoord + axis * offset * radius;
        float4 sampleColor = blur_input_color_at(sampleCoord, readScratch);
        weightedRgb += sampleColor.rgb * sampleColor.a * sampleWeight;
        alphaSum += sampleColor.a * sampleWeight;
        weightSum += sampleWeight;
    }

    float sourceAlpha = weightSum > 0.0001 ? alphaSum / weightSum : 0.0;
    float3 sourceRgb = alphaSum > 0.0001 ? weightedRgb / alphaSum : (float3)(0.0);
    return float4(sourceRgb, sourceAlpha);
}

float4 sample_axis_blur(int2 pixel, float2 axis, float radius, bool readScratch) {
    return sample_axis_blur_at((float2)(pixel), axis, radius, readScratch);
}

float4 liquid_diffuse(float2 samplePoint, float radius, float2 axis, bool readScratch) {
    int reach = int(ceil(radius * 0.40));
    float falloff = -3.125 / (radius * radius);
    float4 centre = blur_input_color_at(samplePoint, readScratch);
    float3 colour = centre.rgb * centre.a;
    float alpha = centre.a, total = 1.0;
    [loop] for (int tap = 1; tap <= reach; ++tap) {
        float offset = float(tap) * 2.0 - 0.5;
        float weight = 2.0 * exp(falloff * offset * offset);
        for (int direction = -1; direction <= 1; direction += 2) {
            float4 value = blur_input_color_at(samplePoint + axis * (offset * float(direction)), readScratch);
            colour += value.rgb * (value.a * weight);
            alpha += value.a * weight;
            total += weight;
        }
    }
    return float4(colour / max(alpha, 0.0001), alpha / total);
}

float4 liquid_backdrop(float2 samplePoint, float radius, float diffusion, bool painted, bool preserveColour, float2 normal, float footprint, float4 wide) {
    if (!painted && diffusion <= 0.0 && footprint <= 1.0) return blur_input_color_at(samplePoint, false);
    if (painted) return sample_axis_blur_at(samplePoint, float2(0.0, 1.0), radius, true);
    if (diffusion >= 0.999) return wide;
    float2 across = dot(normal, normal) > 0.01 ? normal : float2(0.0, 1.0);
    float2 along = diffusion > 0.0 ? float2(-across.y, across.x) * 0.5 : (float2)(0.0);
    float4 detail = (float4)(0.0);
    [loop] for (int tap = 0; tap < 4; ++tap)
        detail += blur_input_color_at(samplePoint + across * ((float(tap) - 1.5) * 0.25 * footprint) +
            along * float(tap % 2 * 2 - 1), false);
    detail *= 0.25;
    if (diffusion <= 0.0) return detail;
    if (!preserveColour) detail.rgb = lerp(detail.rgb, min(detail.rgb, wide.rgb), 0.70);
    return lerp(detail, wide, diffusion);
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {

    uint tail = (pc.data.y >> 1u);
    uint2 exactExtent = dispatchGroups.xy * 8u -
        uint2(tail & 7u, (tail >> 3u) & 7u);
    if (any((dispatchThread.xy >= exactExtent))) return;
    int2 pixel = dispatch_origin() + (int2)(dispatchThread.xy);
    VIBRANCE_IMAGE_SIZE(uiBlurSurface, screenSize);
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= screenSize.x || pixel.y >= screenSize.y) {
        return;
    }

    if ((pc.data.y & STYLE_CLEAR) != 0u) {
        uiBlurSurface[pixel] = (float4)(0.0);
        return;
    }

    if ((pc.data.y & STYLE_BLUR_COMPOSITE) != 0u) {
        if ((pc.data.y & STYLE_BLUR_CLAMP_TO_CLIP) != 0u &&
            (pixel.x < int(ceil(pc.uvRect.x)) ||
                pixel.x >= int(floor(pc.uvRect.x + pc.uvRect.z)))) {

            return;
        }
        float4 src = uiBlurSurface[pixel];
        if (pc.effect0.z > 0.5) {

            float2 p = (float2)(pixel) + (float2)(0.5);
            float coverage = clamp(shape_mask(p) * inherited_shape_mask(p) *
                pc.effect0.w * blur_gradient_alpha_factor(p), 0.0, 1.0);
            if (coverage <= 0.001) {
                return;
            }
            float4 dst = sceneColorBuffer[pixel];
            if ((pc.data.y & STYLE_BLUR_PRESERVE_SOURCE_ALPHA) != 0u) {
                sceneColorBuffer[pixel] = float4(lerp(dst.rgb, src.rgb, coverage), dst.a);
                return;
            }
            if ((pc.data.z & BLUR_USE_STATIC_BACKDROP) != 0u &&
                (pc.data.y & (STYLE_LIQUID_GLASS | STYLE_LIQUID_PAINTED_SURFACE)) ==
                    (STYLE_LIQUID_GLASS | STYLE_LIQUID_PAINTED_SURFACE)) {
                float4 cached = uiStaticSurface[pixel];
                float4 combined = blend_over(cached, dst);
                float combinedAlpha = lerp(combined.a, src.a, coverage);
                float alpha = cached.a < 1.0 ?
                    clamp((combinedAlpha - cached.a) / (1.0 - cached.a), 0.0, 1.0) :
                    lerp(dst.a, 1.0, coverage);
                float3 premultiplied = lerp(combined.rgb * combined.a, src.rgb * src.a, coverage) -
                    cached.rgb * cached.a * (1.0 - alpha);
                float3 colour = alpha > 0.0001 ? clamp(premultiplied / alpha, 0.0, 1.0) : (float3)(0.0);
                sceneColorBuffer[pixel] = float4(colour, alpha);
                return;
            }
            float alpha = lerp(dst.a, src.a, coverage);
            float3 premultiplied = lerp(dst.rgb * dst.a, src.rgb * src.a, coverage);
            sceneColorBuffer[pixel] = float4(alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0), alpha);
            return;
        }
        if (src.a <= 0.001) {
            return;
        }

        float4 dst = sceneColorBuffer[pixel];
        sceneColorBuffer[pixel] = blend_over(dst, src);
        return;
    }

    float radius = clamp(pc.effect0.x, 0.0, 48.0);
    float diffusionRadius = radius;
    bool liquidMaterial = (pc.data.y & STYLE_LIQUID_GLASS) != 0u;
    bool paintedMaterial = (pc.data.y & STYLE_LIQUID_PAINTED_SURFACE) != 0u;
    if (liquidMaterial && !paintedMaterial && diffusionRadius > 0.5)
        radius = max(radius, min(liquid_short_side() * 0.5, 28.5));
    uint passIndex = blur_pass_index();
    if ((pc.data.y & STYLE_BLUR_HORIZONTAL) != 0u) {
        tempSurface[pixel] = liquidMaterial && !paintedMaterial && diffusionRadius > 0.5 ?
            liquid_diffuse((float2)(pixel), radius, float2(1.0, 0.0), false) :
            sample_axis_blur(pixel, blur_axis(passIndex, false), radius, false);
        return;
    }

    if ((pc.data.y & STYLE_BLUR_VERTICAL) == 0u) {
        return;
    }

    if ((pc.data.y & STYLE_BLUR_FOREGROUND_GROUP_SOURCE) != 0u) {
        float4 blurred = sample_axis_blur(pixel, blur_axis(passIndex, true), radius, true);
        float y = float(pixel.y) + 0.5;
        if (pc.color2.z > 0.0) blurred.a *= smoothstep(0.0, pc.color2.z, y - pc.color2.x);
        if (pc.color2.w > 0.0) blurred.a *= smoothstep(0.0, pc.color2.w, pc.color2.y - y);
        uiBlurSurface[pixel] = float4(blurred.rgb, clamp(blurred.a * pc.effect0.w, 0.0, 1.0));
        return;
    }

    float2 p = (float2)(pixel) + (float2)(0.5);
    float boundsPad = max(shape_feather(), shape_softness()) + primitive_bounds_padding();
    if (p.x < pc.rect.x - boundsPad ||
        p.y < pc.rect.y - boundsPad ||
        p.x > pc.rect.x + pc.rect.z + boundsPad ||
        p.y > pc.rect.y + pc.rect.w + boundsPad) {
        return;
    }

    float mask = shape_mask(p);
    mask *= inherited_shape_mask(p);
    if (mask <= 0.001) {
        return;
    }

    float4 source;
    if ((pc.data.y & STYLE_LIQUID_GLASS) != 0u) {
        float distance = shape_sdf(p);
        float3 lens = liquid_lens_shape(p);
        float opticalScale = max(pc.effect0.z, 0.5);
        float clarity = glass_clarity(diffusionRadius);
        float shortSide = min(lens.x, lens.y);
        bool paintedGlass = (pc.data.y & STYLE_LIQUID_PAINTED_SURFACE) != 0u;
        bool preserveColour = (pc.data.y & STYLE_LIQUID_PRESERVE_BACKDROP_COLOUR) != 0u;
        bool compactLens = (pc.data.y & STYLE_LIQUID_COMPACT_LENS) != 0u;
        bool sliderLens = compactLens && (pc.data.y & STYLE_LIQUID_SLIDER_LENS) != 0u;
        float lensPresence = compactLens ? float((pc.data.z >> 21u) & 255u) / 255.0 : 1.0;
        float edge = compactLens ? shortSide * 0.5 + 1.0 :
            glass_edge_thickness(lens.x, lens.y, clarity, opticalScale);
        float rimWidth = paintedGlass ? glass_rim_width(shortSide) : opticalScale;
        float rimReach = paintedGlass ? 5.0 : 8.0;
        float2 normal = (float2)(0.0);
        if (glass_lens_band(distance, edge, pc.rect.z, pc.rect.w, 1.0) > 0.0 || distance > -rimReach * rimWidth) {
#if defined(VIBRANCE_DIRECTX12) || defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
            const float2 glassBlurOffsets[4] = { float2(0.5, 0.0), float2(-0.5, 0.0),
                float2(0.0, 0.5), float2(0.0, -0.5) };
            float4 distances;
            [loop] for (int sampleIndex = 0; sampleIndex < 4; ++sampleIndex)
                distances[sampleIndex] = shape_sdf(p + glassBlurOffsets[sampleIndex]);
            normal = distances.xz - distances.yw;
#else
            normal = float2(shape_sdf(p + float2(0.5, 0.0)) - shape_sdf(p - float2(0.5, 0.0)),
                shape_sdf(p + float2(0.0, 0.5)) - shape_sdf(p - float2(0.0, 0.5)));
#endif
            normal /= max(length(normal), 0.0001);
        }
        float band = glass_lens_band(distance, edge, pc.rect.z, pc.rect.w, normal.x);
        float2 lensNormal = normal;
        uint primitive = pc.data.x & 255u;
        if (!compactLens && band > 0.0 && (primitive == PRIMITIVE_RECTANGLE ||
            primitive == PRIMITIVE_ROUNDED_RECTANGLE || primitive == PRIMITIVE_SQUIRCLE)) {
            float normalX, normalY;
            glass_corner_normal(p.x - pc.rect.x, p.y - pc.rect.y, pc.rect.z, pc.rect.w,
                primitive == PRIMITIVE_RECTANGLE ? 0.0 : lens.z,
                normal.x, normal.y, normalX, normalY);
            lensNormal = float2(normalX, normalY);
        }
        float strength = float(pc.data.z & 127u) / 127.0;
        float bend = glass_refraction_strength(lens.x, lens.y, strength, clarity, opticalScale);
        if (paintedGlass) bend *= 0.15;
        float2 lensOffset;
        float2 local = p - pc.rect.xy;
        float lensPower = lensPresence * strength / 0.70;
        if (compactLens) {
            lensOffset = normal * lensPower * (sliderLens ? glass_knob_offset(distance, shortSide) :
                glass_magnifier_offset(distance, shortSide, 0.0));
        } else {
            float offsetX, offsetY;
            glass_lens_offset(distance, edge, bend, lensNormal.x, lensNormal.y,
                local.x, local.y, pc.rect.z, pc.rect.w, offsetX, offsetY);
            lensOffset = float2(offsetX, offsetY);
        }
        float2 samplePoint = (float2)(pixel) + lensOffset;
        float2 opticalNormal = lensNormal;
        float footprint = compactLens ? clamp(abs(1.0 + lensPower * (sliderLens ?
            glass_knob_offset(distance + 0.5, shortSide) - glass_knob_offset(distance - 0.5, shortSide) :
            glass_magnifier_offset(distance + 0.5, shortSide, 0.0) -
                glass_magnifier_offset(distance - 0.5, shortSide, 0.0))), 1.0, 8.0) :
            !paintedGlass && bend > 0.0 && band > 0.0 ? glass_lens_footprint(
            distance, edge, bend, lensNormal.x, lensNormal.y, local.x, local.y, pc.rect.z, pc.rect.w) : 1.0;
        float diffusion = compactLens || paintedGlass ? glass_rim_diffusion(diffusionRadius, band) :
            glass_panel_diffusion(diffusionRadius, band, shortSide, opticalScale);
        bool opticalTone = strength > 0.0 || diffusionRadius > 0.5;
        float4 wide = !paintedGlass && diffusion > 0.0 ?
            liquid_diffuse(samplePoint, radius, float2(0.0, 1.0), true) : (float4)(0.0);
#if !defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
        source = !opticalTone && !paintedGlass ? blur_input_color_at(samplePoint, false) :
            liquid_backdrop(samplePoint, radius, diffusion, paintedGlass, preserveColour, opticalNormal, footprint, wide);
#endif
        float spread = float((pc.data.z >> 7u) & 127u) / 127.0;
        float dispersion = compactLens ? 0.0 :
            glass_dispersion_strength(spread) * band * (1.0 - diffusion * 0.75);

#if defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
        int opticalSamples = dispersion > 0.0 ? 3 : 1;
        [loop] for (int sampleIndex = 0; sampleIndex < opticalSamples; ++sampleIndex) {
            float direction = sampleIndex == 1 ? 1.0 : -1.0;
            float2 opticalPoint = sampleIndex == 0 ? samplePoint : samplePoint + opticalNormal * (dispersion * direction);
            float sampleDiffusion = sampleIndex == 0 && !opticalTone && !paintedGlass ? 0.0 : diffusion;
            float4 backdrop = liquid_backdrop(opticalPoint, radius, sampleDiffusion, paintedGlass, preserveColour,
                opticalNormal, footprint, wide);
            if (sampleIndex == 0) source = backdrop;
            else if (sampleIndex == 1) source.r = backdrop.r;
            else source.b = backdrop.b;
        }
#else
        if (dispersion > 0.0) {
#if defined(VIBRANCE_DIRECTX12)
            [loop] for (int channel = 0; channel <= 2; channel += 2) {
                float direction = channel == 0 ? 1.0 : -1.0;
                float4 dispersed = liquid_backdrop(samplePoint + opticalNormal * (dispersion * direction),
                    radius, diffusion, paintedGlass, preserveColour, opticalNormal, footprint, wide);
                source[channel] = dispersed[channel];
            }
#else
            source.r = liquid_backdrop(samplePoint + opticalNormal * dispersion, radius, diffusion, paintedGlass, preserveColour, opticalNormal, footprint, wide).r;
            source.b = liquid_backdrop(samplePoint - opticalNormal * dispersion, radius, diffusion, paintedGlass, preserveColour, opticalNormal, footprint, wide).b;
#endif
        }
#endif
        float magnifierSpread = compactLens && !sliderLens ? glass_magnifier_spread(distance, shortSide) * lensPower : 0.0;
        if (magnifierSpread > 0.02) {
            float2 along = float2(-normal.y, -normal.x);
            float3 spectrum = source.rgb * float3(0.0, 1.0 / 3.0, 0.0);
            [loop] for (int tapIndex = 0; tapIndex < 6; ++tapIndex) {
                float shift = (float(tapIndex) - 2.5) * 0.5;
                shift += shift > 0.0 ? 0.25 : -0.25;
                float2 tapPoint = (float2)(pixel) + normal * lensPower * glass_magnifier_offset(distance, shortSide, shift * (normal.y * normal.y - normal.x * normal.x)) +
                    along * shift * magnifierSpread;
                float3 tap = liquid_backdrop(tapPoint, radius, diffusion, paintedGlass, preserveColour,
                    opticalNormal, footprint, wide).rgb;
                spectrum += tap * float3(shift > 0.25 ? 1.0 : 0.0, abs(shift) < 0.75 ? 1.0 : 0.0, shift < -0.25 ? 1.0 : 0.0) / 3.0;
            }
            source.rgb = spectrum;
        }
        float rimStrength = float((pc.data.z >> 14u) & 127u) / 127.0;
        float surround = compactLens || paintedGlass ? 0.0 : liquid_surround(distance, rimStrength, clarity);
        if (surround > 0.0) {
            float4 nearby = (float4)(0.0);
            float2 tangent = float2(-normal.y, normal.x);
            float outward = min(20.0, shortSide * 0.5);
            [loop] for (int tap = 0; tap < 6; ++tap) {
                float4 value = blur_input_color_at((float2)(pixel) + normal * outward * (tap < 3 ? 0.6 : 1.4) +
                    tangent * outward * 0.6 * float(tap % 3 - 1), false);
                nearby += float4(value.rgb * value.a, value.a);
            }
            source.rgb = lerp(source.rgb, nearby.rgb / max(nearby.a, 0.0001), surround * nearby.a / 6.0);
        }
        if (!paintedGlass && !preserveColour && opticalTone)
            source.rgb = liquid_tone(source.rgb, clarity,
                compactLens ? 0.0 : glass_panel_tone(shortSide, opticalScale));
        if (sliderLens) source.rgb = lerp(source.rgb, source.rgb * 0.906 + 0.094, lensPresence);
        if (distance > -rimReach * rimWidth) {
            float phase = float((pc.data.z >> 21u) & 255u) / 255.0 * 6.2831853;
            float light = compactLens ? lensPresence * (sliderLens ? 0.55 : 0.75) :
                (pc.data.y & STYLE_LIQUID_STATIC_RIM) != 0u ? 1.0 :
                0.7 + 0.3 * cos(phase + (p.x - pc.rect.x) / max(pc.rect.z, 1.0) * 3.14159265 + normal.y * 0.8);
            float rim = float((pc.data.z >> 14u) & 127u) / 127.0;
            float highlight, shade;
            glass_rim_response(distance, rimWidth, normal.x, normal.y, rim, light, paintedGlass, highlight, shade);
            if (compactLens) source.rgb = max(source.rgb - glass_thumb_shade(distance, rimWidth, normal.x, rim) * lensPresence, (float3)(0.0));
            else source.rgb *= 1.0 - shade;
            if (compactLens) {
                source.rgb += liquid_highlight((float3)(0.0), highlight, clarity);
            } else if (!paintedGlass) {
                source.rgb = liquid_highlight(source.rgb, highlight, clarity);
            } else if (highlight > 0.001) {

                float reach = min(shortSide * 1.6, 120.0);
                float spread = min(shortSide * 0.40, 24.0);
#if !defined(VIBRANCE_METAL)
                spread = min(shortSide * 0.65, 40.0);
#endif
                float2 tangent = float2(-normal.y, normal.x);
                float3 nearby = (float3)(0.0);
#if defined(VIBRANCE_DIRECTX12) || defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
                [loop]
#endif
                for (int row = 0; row < 3; ++row) {
                    float radialWeight = row == 1 ? 0.5 : 0.25;
                    float2 centre = (float2)(pixel) + normal * reach * (0.15 + 0.35 * float(row));
#if defined(VIBRANCE_DIRECTX12) || defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
                    [loop]
#endif
                    for (int column = 0; column < 3; ++column) {
                        float weight = radialWeight * (column == 1 ? 0.5 : 0.25);
                        nearby += blur_input_color_at(centre + tangent * spread * float(column - 1), false).rgb * weight;
                    }
                }
                float energy = max(nearby.r, max(nearby.g, nearby.b));
                float3 rimColour = lerp((float3)(1.0), nearby / max(energy, 0.0001),
                    smoothstep(0.0, 0.18, energy) * 0.95) *
                    lerp(0.85, 1.0, smoothstep(0.0, 0.65, energy));
                if (paintedGlass) rimColour = lerp(rimColour, min(source.rgb * 1.12 + 0.08, (float3)(1.0)), 0.82);
                float chroma = max(source.r, max(source.g, source.b)) - min(source.r, min(source.g, source.b));
                float lightFinish = paintedGlass ? smoothstep(0.65, 0.88,
                    dot(source.rgb, float3(0.2126, 0.7152, 0.0722))) * (1.0 - smoothstep(0.08, 0.18, chroma)) : 0.0;
                float reflectionWhite = paintedGlass ? lerp(1.0, 1.18, lightFinish) : 2.2;
                source.rgb += max((float3)(reflectionWhite) - source.rgb, (float3)(0.0)) * rimColour * highlight;
            }
        }
    } else {
        source = sample_axis_blur(pixel, blur_axis(passIndex, true), radius, true);
    }
    float gradientAlpha = blur_gradient_alpha_factor(p);
    if (pc.effect0.z > 0.5) {

        uiBlurSurface[pixel] = source;
        return;
    }
    float4 blurred = float4(source.rgb, clamp(source.a * pc.effect0.w * mask * gradientAlpha, 0.0, 1.0));
    if (blurred.a <= 0.001) {
        return;
    }

    float4 dst = uiBlurSurface[pixel];
    uiBlurSurface[pixel] = blend_over(dst, blurred);
}
