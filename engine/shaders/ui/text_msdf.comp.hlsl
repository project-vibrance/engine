// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "common/bindings.hlsli"
#include "common/sdf.hlsli"
#include "common/colour.hlsli"
#include "common/image.hlsli"
#include "common/renderer2d_constants.hlsli"

static const uint STYLE_GRADIENT = 1u << 0;
static const uint STYLE_OUTLINE = 1u << 1;
static const uint STYLE_SHADOW = 1u << 3;
static const uint STYLE_GLOW = 1u << 4;
static const uint STYLE_BLUR = 1u << 5;
static const uint STYLE_ATLAS_TEXT = 1u << 8;
static const uint STYLE_COLOUR_GLYPH = 1u << 10;
static const uint STYLE_SHAPE_MASK = 1u << 15;
static const uint STYLE_TEXT_EDGE_FADE = 1u << 25;
static const uint PRIMITIVE_RECTANGLE = 1u;
static const uint PRIMITIVE_ROUNDED_RECTANGLE = 2u;
static const uint PRIMITIVE_ELLIPSE = 3u;
static const uint PRIMITIVE_SQUIRCLE = 6u;
static const uint PRIMITIVE_NOTCHED_SQUIRCLE = 7u;
static const uint TEXT_PASS_ALL = 0u;
static const uint TEXT_PASS_UNDERLAY = 1u;
static const uint TEXT_PASS_FOREGROUND = 2u;
static const uint TEXT_PASS_MASK = 3u;
static const uint TEXT_WEIGHT_SHIFT = 2u;
static const uint TEXT_WEIGHT_MASK = 4095u;
static const int TEXT_WEIGHT_BIAS = 2048;
static const float TEXT_WEIGHT_SCALE = 256.0;
static const uint TEXT_EDGE_FADE_MASK = 255u;
static const uint TEXT_EDGE_FADE_START_SHIFT = 14u;
static const uint TEXT_EDGE_FADE_END_SHIFT = 22u;
static const uint TEXT_EDGE_FADE_MODE_SHIFT = 30u;
static const uint TEXT_EDGE_FADE_MODE_MASK = 3u;
static const uint TEXT_EDGE_FADE_LEFT = 1u;
static const uint TEXT_EDGE_FADE_RIGHT = 2u;
static const int TEXT_EDGE_FADE_BIAS = 128;
static const float TEXT_EDGE_FADE_SCALE = 4.0;
static const float SDF_EDGE = 180.0 / 255.0;

VIBRANCE_METAL_TEXTURE(1) VIBRANCE_IMAGE_FORMAT("rgba8") RWTexture2D<float4> colorBuffer : register(u1, space0);
VIBRANCE_METAL_TEXTURE(0) VIBRANCE_IMAGE_FORMAT("rgba8") VIBRANCE_READ_ONLY RWTexture2D<float4> fontAtlas : register(u3, space1);

#ifdef VIBRANCE_TEXT_BATCH
VIBRANCE_METAL_BUFFER(0) StructuredBuffer<Renderer2DConstants> glyphs : register(t0, space2);
#ifndef VIBRANCE_METAL
struct TextBatchDispatch
{
    uint4 data;
};
VIBRANCE_PUSH_CONSTANT(TextBatchDispatch, textBatch);
#endif
static Renderer2DConstants pc;
#else
VIBRANCE_PUSH_CONSTANT(Renderer2DConstants, pc);
#endif

static int2 atlasDimensions;
static float atlasPixelsPerScreenPixel;

int2 dispatch_origin() {
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> 16u) & 65535u));
}

int2 dispatch_extent() {
    return int2(int(pc.data.x & 65535u), int((pc.data.x >> 16u) & 65535u));
}

float median(float r, float g, float b) {
    return max(min(r, g), min(max(r, g), b));
}

float pseudo_glyph_sdf(float2 uv) {
    float glyphCount = max(1.0, floor(pc.rect.z / max(pc.rect.w * 0.52, 1.0)));
    float2 cell = float2(frac(uv.x * glyphCount), uv.y);

    float stem = abs(cell.x - 0.28) - 0.075;
    float2 bowlPos = (cell - float2(0.52, 0.52)) * float2(1.15, 0.9);
    float bowl = abs(length(bowlPos) - 0.28) - 0.055;
    float cap = abs(cell.y - 0.24) - 0.055;
    float sdf = min(min(stem, bowl), cap);
    return sdf * pc.rect.w;
}

float msdf_alpha(float2 uv, float offset) {
    float sdf = pseudo_glyph_sdf(uv) - offset;
    float pxRange = max(pc.effect0.x, 1.0);
    float3 msdf = (float3)(0.5 - sdf / pxRange);
    float signedDistance = median(msdf.r, msdf.g, msdf.b) - 0.5;
    return clamp(signedDistance * pxRange + 0.5, 0.0, 1.0);
}

int2 font_atlas_size() {
    return atlasDimensions;
}

float load_font_atlas(int2 pixel) {
    float4 packed = fontAtlas[int2(pixel.x / 4, pixel.y)];
    return packed[pixel.x & 3];
}

float sample_font_atlas(float2 atlasUv) {
    int2 atlasSize = font_atlas_size();
    float2 texel = clamp(atlasUv, (float2)(0.0), (float2)(1.0)) * (float2)(atlasSize) - (float2)(0.5);
    int2 basePixel = (int2)(floor(texel));
    float2 blend = frac(texel);
    int2 maximumPixel = atlasSize - (int2)(1);
    int2 p00 = clamp(basePixel, (int2)(0), maximumPixel);
    int2 p10 = clamp(basePixel + int2(1, 0), (int2)(0), maximumPixel);
    int2 p01 = clamp(basePixel + int2(0, 1), (int2)(0), maximumPixel);
    int2 p11 = clamp(basePixel + int2(1, 1), (int2)(0), maximumPixel);
    float top = lerp(
        load_font_atlas(p00),
        load_font_atlas(p10),
        blend.x);
    float bottom = lerp(
        load_font_atlas(p01),
        load_font_atlas(p11),
        blend.x);
    return lerp(top, bottom, blend.y);
}

float4 sample_colour_glyph(float2 localUv) {
    if (any((localUv < (float2)(0.0))) || any((localUv > (float2)(1.0)))) return (float4)(0.0);
    VIBRANCE_IMAGE_SIZE(fontAtlas, dimensions);
    float2 texel = lerp(pc.uvRect.xy, pc.uvRect.zw, localUv) * (float2)(dimensions) - (float2)(0.5);
    int2 base = (int2)(floor(texel));
    float2 weight = frac(texel);
    int2 maximum = dimensions - (int2)(1);
    float4 top = lerp(fontAtlas[clamp(base, (int2)(0), maximum)],
        fontAtlas[clamp(base + int2(1, 0), (int2)(0), maximum)], weight.x);
    float4 bottom = lerp(fontAtlas[clamp(base + int2(0, 1), (int2)(0), maximum)],
        fontAtlas[clamp(base + int2(1, 1), (int2)(0), maximum)], weight.x);
    float4 colour = lerp(top, bottom, weight.y);
    if (colour.a > 0.0001) colour.rgb /= colour.a;
    return colour;
}

float atlas_pixels_per_screen_pixel() {
    return atlasPixelsPerScreenPixel;
}

float atlas_signed_distance_pixels(float2 localUv) {
    float2 clampedUv = clamp(localUv, (float2)(0.0), (float2)(1.0));
    float2 atlasUv = lerp(pc.uvRect.xy, pc.uvRect.zw, clampedUv);
    float range = max(pc.effect0.x, 1.0);
    float atlasDistance = (sample_font_atlas(atlasUv) - SDF_EDGE) * range / SDF_EDGE;
    float2 outsidePixels = (localUv - clampedUv) * pc.rect.zw;
    return atlasDistance / atlas_pixels_per_screen_pixel() - length(outsidePixels);
}

float pseudo_signed_distance_pixels(float2 localUv) {
    float2 clampedUv = clamp(localUv, (float2)(0.0), (float2)(1.0));
    float2 outsidePixels = (localUv - clampedUv) * pc.rect.zw;
    return -pseudo_glyph_sdf(clampedUv) - length(outsidePixels);
}

float glyph_signed_distance_pixels(float2 localUv, bool atlasText) {
    return atlasText ? atlas_signed_distance_pixels(localUv) : pseudo_signed_distance_pixels(localUv);
}

float glyph_weight_expansion_pixels() {
    uint packed = (pc.data.z >> TEXT_WEIGHT_SHIFT) & TEXT_WEIGHT_MASK;
    return float(int(packed) - TEXT_WEIGHT_BIAS) / TEXT_WEIGHT_SCALE;
}

float text_edge_fade_alpha(float2 samplePoint) {
    if ((pc.data.y & STYLE_TEXT_EDGE_FADE) == 0u) {
        return 1.0;
    }
    uint mode =
        (pc.data.z >> TEXT_EDGE_FADE_MODE_SHIFT) &
        TEXT_EDGE_FADE_MODE_MASK;
    float fadeStart = float(int(
        (pc.data.z >> TEXT_EDGE_FADE_START_SHIFT) & TEXT_EDGE_FADE_MASK) -
        TEXT_EDGE_FADE_BIAS) / TEXT_EDGE_FADE_SCALE;
    float fadeEnd = float(int(
        (pc.data.z >> TEXT_EDGE_FADE_END_SHIFT) & TEXT_EDGE_FADE_MASK) -
        TEXT_EDGE_FADE_BIAS) / TEXT_EDGE_FADE_SCALE;
    float localX = samplePoint.x - pc.rect.x;
    float t = clamp(
        (localX - fadeStart) / max(fadeEnd - fadeStart, 0.001),
        0.0,
        1.0);

    t = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    if (mode == TEXT_EDGE_FADE_LEFT) {
        return t;
    }
    if (mode == TEXT_EDGE_FADE_RIGHT) {
        return 1.0 - t;
    }
    return 1.0;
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

float atlas_sdf_alpha(float2 localUv, float expansionPixels) {
    float distance = atlas_signed_distance_pixels(localUv) + expansionPixels;
    float edgeSoftness = 0.72;
    return smoothstep(-edgeSoftness, edgeSoftness, distance);
}

float glyph_alpha(float2 localUv, bool atlasText, float expansionPixels) {
    if (atlasText) {
        return atlas_sdf_alpha(localUv, expansionPixels);
    }

    if (localUv.x < 0.0 || localUv.y < 0.0 || localUv.x > 1.0 || localUv.y > 1.0) {
        return 0.0;
    }

    return msdf_alpha(localUv, -expansionPixels);
}

float atlas_boundary_fade(float2 localUv, bool atlasText, float radiusPixels) {
    if (!atlasText) {
        return 1.0;
    }

    if (radiusPixels > 0.5) {
        float2 outsideUv = max(max(-localUv, localUv - (float2)(1.0)), (float2)(0.0));
        float outsidePixels = length(outsideUv * pc.rect.zw);
        return 1.0 - smoothstep(max(radiusPixels * 0.78, 1.0), radiusPixels + 1.0, outsidePixels);
    }

    float2 edgePixels = min(localUv, (float2)(1.0) - localUv) * pc.rect.zw;
    float edgeDistance = min(edgePixels.x, edgePixels.y);
    float rangeScreen = max(pc.effect0.x / atlas_pixels_per_screen_pixel(), 1.0);
    float fadeWidth = clamp(min(max(radiusPixels, 1.0) * 0.35, rangeScreen * 0.22), 1.0, 10.0);
    return smoothstep(0.0, fadeWidth, edgeDistance);
}

float blurred_glyph_alpha(float2 localUv, bool atlasText, float radiusPixels, float expansionPixels) {
    float radius = max(radiusPixels, 0.0);
    if (radius <= 0.5) {
        return glyph_alpha(localUv, atlasText, expansionPixels);
    }

    float distance = glyph_signed_distance_pixels(localUv, atlasText) + expansionPixels;
    float outsideDistance = max(-distance, 0.0);
    float sigma = max(radius * 0.46, 0.75);
    float gaussian = exp(-(outsideDistance * outsideDistance) / (2.0 * sigma * sigma));
    float cutoff = 1.0 - smoothstep(max(radius * 0.45, 0.0), radius + 1.0, outsideDistance);
    float insideCoverage = smoothstep(-0.72, 0.72, distance);
    float coverage = max(insideCoverage, gaussian * cutoff);
    return clamp(coverage * atlas_boundary_fade(localUv, atlasText, radius), 0.0, 1.0);
}

float shadow_alpha(float2 localUv, bool atlasText) {
    return blurred_glyph_alpha(localUv, atlasText, pc.effect1.z, glyph_weight_expansion_pixels());
}

float4 fill_color(float2 uv) {
    if ((pc.data.y & STYLE_GRADIENT) == 0u) {
        return pc.color0;
    }

    if ((pc.data.y & STYLE_ATLAS_TEXT) != 0u) {
        float t = clamp(uv.x * 0.8 + uv.y * 0.2, 0.0, 1.0);
        return lerp(pc.color0, pc.color1, t);
    }

    float2 a = pc.uvRect.xy;
    float2 b = pc.uvRect.zw;
    float2 axis = b - a;
    float denom = max(dot(axis, axis), 0.0001);
    float t = clamp(dot(uv - a, axis) / denom, 0.0, 1.0);
    return lerp(pc.color0, pc.color1, t);
}

float4 shade_text_sample(
    float2 samplePoint,
    bool atlasText,
    bool renderUnderlay,
    bool renderForeground,
    bool renderGlow) {
    float2 uv = (samplePoint - pc.rect.xy) / max(pc.rect.zw, (float2)(1.0));

    if ((pc.data.y & STYLE_COLOUR_GLYPH) != 0u) {
        if (!renderForeground) return (float4)(0.0);
        float4 colour = sample_colour_glyph(uv);
        colour.a *= pc.color0.a * pc.effect0.w * inherited_shape_mask_alpha(samplePoint) * text_edge_fade_alpha(samplePoint);
        return colour;
    }

    float fillAlpha = 0.0;
    float outlineAlpha = 0.0;
    float weightExpansion = glyph_weight_expansion_pixels();
    if (renderForeground || renderGlow) {
        fillAlpha = atlasText ?
            atlas_sdf_alpha(uv, weightExpansion) :
            msdf_alpha(clamp(uv, (float2)(0.0), (float2)(1.0)), -weightExpansion);
        if ((pc.data.y & STYLE_OUTLINE) != 0u) {
            float outlineExpansion = weightExpansion + pc.effect0.y;
            float outlineCoverage = atlasText ?
                atlas_sdf_alpha(uv, outlineExpansion) :
                msdf_alpha(clamp(uv, (float2)(0.0), (float2)(1.0)), -outlineExpansion);
            outlineAlpha = max(outlineCoverage - fillAlpha, 0.0);
        }
    }

    float4 src = (float4)(0.0);
    if (renderUnderlay && (pc.data.y & STYLE_SHADOW) != 0u) {
        float2 shadowUv = (samplePoint - pc.effect1.xy - pc.rect.xy) / max(pc.rect.zw, (float2)(1.0));
        float shadowCoverage = shadow_alpha(shadowUv, atlasText);
        float shadowAlpha = shadowCoverage * pc.color2.a * pc.effect0.w * 0.52;
        src = blend_over(src, float4(pc.color2.rgb, shadowAlpha));
    }

    if (renderGlow) {
        float glowCoverage = blurred_glyph_alpha(uv, atlasText, pc.effect0.z, weightExpansion);
        float glowAlpha = max(glowCoverage - fillAlpha - outlineAlpha, 0.0) * 0.85;
        if (glowAlpha > 0.001) {
            src = blend_over(src, float4(pc.color2.rgb, pc.color2.a * glowAlpha * pc.effect0.w));
        }
    }

    if (renderForeground) {
        float2 fillUv = clamp(uv, (float2)(0.0), (float2)(1.0));
        if (outlineAlpha > 0.001) {
            src = blend_over(src, float4(pc.color2.rgb, pc.color2.a * outlineAlpha * pc.effect0.w));
        }

        float4 fillLayer = fill_color(fillUv);
        fillLayer.a *= fillAlpha * pc.effect0.w;
        src = blend_over(src, fillLayer);
    }

    src.a *= inherited_shape_mask_alpha(samplePoint) *
        text_edge_fade_alpha(samplePoint);
    return src.a > 0.001 ? src : (float4)(0.0);
}

float4 resolve_text(
    float2 pixelCenter,
    bool atlasText,
    bool renderUnderlay,
    bool renderForeground,
    bool renderGlow) {

    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
#if defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
    [loop]
#endif
    for (int y = 0; y < 4; ++y) {
#if defined(VIBRANCE_VULKAN_SAMPLE_LOOPS)
        [loop]
#endif
        for (int x = 0; x < 4; ++x) {
            float2 offset = (float2(x, y) + (float2)(0.5)) * 0.25 - (float2)(0.5);
            float4 sampleColor = shade_text_sample(
                pixelCenter + offset,
                atlasText,
                renderUnderlay,
                renderForeground,
                renderGlow);
            premultiplied += sampleColor.rgb * sampleColor.a;
            alpha += sampleColor.a;
        }
    }
    premultiplied *= 1.0 / 16.0;
    alpha *= 1.0 / 16.0;

    float3 rgb = alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0);
    return float4(rgb, alpha);
}

void accumulate_text_sample(
    float2 samplePoint,
    float weight,
    bool atlasText,
    bool renderUnderlay,
    bool renderForeground,
    bool renderGlow,
    inout float3 premultiplied,
    inout float alpha,
    inout float weightSum) {
    float4 sampleColor = shade_text_sample(samplePoint, atlasText, renderUnderlay, renderForeground, renderGlow);
    premultiplied += sampleColor.rgb * sampleColor.a * weight;
    alpha += sampleColor.a * weight;
    weightSum += weight;
}

float4 resolve_blurred_text(
    float2 pixelCenter,
    bool atlasText,
    bool renderUnderlay,
    bool renderForeground,
    bool renderGlow) {
    float radius = clamp(pc.effect1.w, 0.0, 40.0);
    if ((pc.data.y & STYLE_BLUR) == 0u || radius <= 0.5) {
        return resolve_text(pixelCenter, atlasText, renderUnderlay, renderForeground, renderGlow);
    }

    float3 premultiplied = (float3)(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float nearRadius = radius * 0.32;
    float midRadius = radius * 0.58;
    float farRadius = radius * 0.88;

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
        accumulate_text_sample(pixelCenter + offsets[index], weights[index],
            atlasText, renderUnderlay, renderForeground, renderGlow,
            premultiplied, alpha, weightSum);
    }
#else
    accumulate_text_sample(pixelCenter, 0.18, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2( nearRadius, 0.0), 0.10, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(-nearRadius, 0.0), 0.10, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(0.0,  nearRadius), 0.10, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(0.0, -nearRadius), 0.10, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2( midRadius,  midRadius), 0.07, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(-midRadius,  midRadius), 0.07, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2( midRadius, -midRadius), 0.07, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(-midRadius, -midRadius), 0.07, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2( farRadius, 0.0), 0.035, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(-farRadius, 0.0), 0.035, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(0.0,  farRadius), 0.035, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
    accumulate_text_sample(pixelCenter + float2(0.0, -farRadius), 0.035, atlasText, renderUnderlay, renderForeground, renderGlow, premultiplied, alpha, weightSum);
#endif

    alpha /= max(weightSum, 0.0001);
    premultiplied /= max(weightSum, 0.0001);
    float3 rgb = alpha > 0.0001 ? premultiplied / alpha : (float3)(0.0);
    return float4(rgb, alpha);
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchThread : SV_DispatchThreadID) {
#ifdef VIBRANCE_TEXT_BATCH
#ifdef VIBRANCE_METAL
    pc = glyphs[dispatchThread.z];
#else
    pc = glyphs[textBatch.data.x + dispatchThread.z];
#endif
#endif
    int2 localPixel = (int2)(dispatchThread.xy);
    int2 exactExtent = dispatch_extent();
    if (localPixel.x >= exactExtent.x || localPixel.y >= exactExtent.y) {
        return;
    }
    int2 pixel = dispatch_origin() + localPixel;
    VIBRANCE_IMAGE_SIZE(colorBuffer, screenSize);
    if (pixel.x < 0 || pixel.y < 0 || pixel.x >= screenSize.x || pixel.y >= screenSize.y) {
        return;
    }

    float2 p = (float2)(pixel) + (float2)(0.5);
    float glyphPad = max(max(pc.effect0.y, pc.effect0.z), pc.effect1.w);
    float shadowPad = max(abs(pc.effect1.x), abs(pc.effect1.y)) + max(pc.effect1.z, 0.0);
    float pad = max(glyphPad, shadowPad) + 2.0;
    float samplePad = pad + 1.0;
    if (p.x < pc.rect.x - samplePad || p.y < pc.rect.y - samplePad ||
        p.x > pc.rect.x + pc.rect.z + samplePad || p.y > pc.rect.y + pc.rect.w + samplePad) {
        return;
    }

    bool atlasText = (pc.data.y & STYLE_ATLAS_TEXT) != 0u;
    if (atlasText) {
        VIBRANCE_IMAGE_SIZE(fontAtlas, packedSize);
        atlasDimensions = int2(packedSize.x * 4, packedSize.y);
        float2 glyphAtlasSize = max((pc.uvRect.zw - pc.uvRect.xy) * (float2)(atlasDimensions), (float2)(1.0));
        float2 atlasPerScreen = glyphAtlasSize / max(pc.rect.zw, (float2)(1.0));
        atlasPixelsPerScreenPixel = max(min(atlasPerScreen.x, atlasPerScreen.y), 0.001);
    }
    uint textPass = pc.data.z & TEXT_PASS_MASK;
    bool renderUnderlay = textPass == TEXT_PASS_ALL || textPass == TEXT_PASS_UNDERLAY;
    bool renderForeground = textPass == TEXT_PASS_ALL || textPass == TEXT_PASS_FOREGROUND;
    bool renderGlow = renderUnderlay && (pc.data.y & STYLE_GLOW) != 0u;

    float4 src = resolve_blurred_text(p, atlasText, renderUnderlay, renderForeground, renderGlow);
    if (src.a <= 0.001) {
        return;
    }

    float4 dst = colorBuffer[pixel];
    colorBuffer[pixel] = blend_over(dst, src);
}
