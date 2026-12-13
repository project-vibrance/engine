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

struct Renderer2DConstants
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

struct Renderer2DConstants_1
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

struct type_StructuredBuffer_Renderer2DConstants
{
    Renderer2DConstants_1 _m0[1];
};

static inline __attribute__((always_inline))
int2 dispatch_extent(thread Renderer2DConstants& pc)
{
    return int2(int(pc.data.x & 65535u), int((pc.data.x >> (16u & 31u)) & 65535u));
}

static inline __attribute__((always_inline))
int2 dispatch_origin(thread Renderer2DConstants& pc)
{
    return int2(int(pc.data.w & 65535u), int((pc.data.w >> (16u & 31u)) & 65535u));
}

static inline __attribute__((always_inline))
float4 sample_colour_glyph(thread const float2& localUv, texture2d<float> fontAtlas, thread Renderer2DConstants& pc)
{
    bool temp_var_logical = true;
    if (!any(localUv < float2(0.0)))
    {
        temp_var_logical = any(localUv > float2(1.0));
    }
    if (temp_var_logical)
    {
        return float4(0.0);
    }
    uint2 _1246 = uint2(fontAtlas.get_width(), fontAtlas.get_height());
    uint2 dimensionsDimensions;
    dimensionsDimensions.x = _1246.x;
    dimensionsDimensions.y = _1246.y;
    int2 dimensions = int2(dimensionsDimensions);
    float2 texel = (mix(pc.uvRect.xy, pc.uvRect.zw, localUv) * float2(dimensions)) - float2(0.5);
    int2 base = int2(floor(texel));
    float2 weight = fract(texel);
    int2 maximum = dimensions - int2(1);
    float4 top = mix(fontAtlas.read(uint2(uint2(clamp(base, int2(0), maximum)))), fontAtlas.read(uint2(uint2(clamp(base + int2(1, 0), int2(0), maximum)))), float4(weight.x));
    float4 bottom = mix(fontAtlas.read(uint2(uint2(clamp(base + int2(0, 1), int2(0), maximum)))), fontAtlas.read(uint2(uint2(clamp(base + int2(1), int2(0), maximum)))), float4(weight.x));
    float4 colour = mix(top, bottom, float4(weight.y));
    if (colour.w > 9.9999997473787516355514526367188e-05)
    {
        float3 _1323 = colour.xyz / float3(colour.w);
        colour = float4(_1323.x, _1323.y, _1323.z, colour.w);
    }
    return colour;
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
float4 decode_notched_mask_params(thread Renderer2DConstants& pc)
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
float sd_rounded_box(thread const float2& p, thread const float2& halfSize, thread const float& radius)
{
    float2 q = abs(p) - precise::max(halfSize - float2(radius), float2(0.0));
    return (length(precise::max(q, float2(0.0))) + precise::min(precise::max(q.x, q.y), 0.0)) - radius;
}

static inline __attribute__((always_inline))
float inherited_shape_mask_alpha(thread const float2& pixel, thread Renderer2DConstants& pc)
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
float text_edge_fade_alpha(thread const float2& samplePoint, thread Renderer2DConstants& pc)
{
    if ((pc.data.y & 33554432u) == 0u)
    {
        return 1.0;
    }
    uint mode = (pc.data.z >> (30u & 31u)) & 3u;
    float fadeStart = float(int((pc.data.z >> (14u & 31u)) & 255u) - 128) / 4.0;
    float fadeEnd = float(int((pc.data.z >> (22u & 31u)) & 255u) - 128) / 4.0;
    float localX = samplePoint.x - pc.rect.x;
    float t = fast::clamp((localX - fadeStart) / precise::max(fadeEnd - fadeStart, 0.001000000047497451305389404296875), 0.0, 1.0);
    t = ((t * t) * t) * ((t * ((t * 6.0) - 15.0)) + 10.0);
    if (mode == 1u)
    {
        return t;
    }
    if (mode == 2u)
    {
        return 1.0 - t;
    }
    return 1.0;
}

static inline __attribute__((always_inline))
float glyph_weight_expansion_pixels(thread Renderer2DConstants& pc)
{
    uint _packed = (pc.data.z >> (2u & 31u)) & 4095u;
    return float(int(_packed) - 2048) / 256.0;
}

static inline __attribute__((always_inline))
int2 font_atlas_size(thread int2& atlasDimensions)
{
    return atlasDimensions;
}

static inline __attribute__((always_inline))
float load_font_atlas(thread const int2& pixel, texture2d<float> fontAtlas)
{
    float4 _packed = fontAtlas.read(uint2(uint2(int2(pixel.x / 4, pixel.y))));
    return _packed[uint(pixel.x & 3)];
}

static inline __attribute__((always_inline))
float sample_font_atlas(thread const float2& atlasUv, texture2d<float> fontAtlas, thread int2& atlasDimensions)
{
    int2 atlasSize = font_atlas_size(atlasDimensions);
    float2 texel = (fast::clamp(atlasUv, float2(0.0), float2(1.0)) * float2(atlasSize)) - float2(0.5);
    int2 basePixel = int2(floor(texel));
    float2 blend = fract(texel);
    int2 maximumPixel = atlasSize - int2(1);
    int2 p00 = clamp(basePixel, int2(0), maximumPixel);
    int2 p10 = clamp(basePixel + int2(1, 0), int2(0), maximumPixel);
    int2 p01 = clamp(basePixel + int2(0, 1), int2(0), maximumPixel);
    int2 p11 = clamp(basePixel + int2(1), int2(0), maximumPixel);
    int2 param_var_pixel = p00;
    int2 param_var_pixel_1 = p10;
    float top = mix(load_font_atlas(param_var_pixel, fontAtlas), load_font_atlas(param_var_pixel_1, fontAtlas), blend.x);
    int2 param_var_pixel_2 = p01;
    int2 param_var_pixel_3 = p11;
    float bottom = mix(load_font_atlas(param_var_pixel_2, fontAtlas), load_font_atlas(param_var_pixel_3, fontAtlas), blend.x);
    return mix(top, bottom, blend.y);
}

static inline __attribute__((always_inline))
float atlas_pixels_per_screen_pixel(thread float& atlasPixelsPerScreenPixel)
{
    return atlasPixelsPerScreenPixel;
}

static inline __attribute__((always_inline))
float atlas_signed_distance_pixels(thread const float2& localUv, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float2 clampedUv = fast::clamp(localUv, float2(0.0), float2(1.0));
    float2 atlasUv = mix(pc.uvRect.xy, pc.uvRect.zw, clampedUv);
    float range = precise::max(pc.effect0.x, 1.0);
    float2 param_var_atlasUv = atlasUv;
    float atlasDistance = ((sample_font_atlas(param_var_atlasUv, fontAtlas, atlasDimensions) - 0.705882370471954345703125) * range) / 0.705882370471954345703125;
    float2 outsidePixels = (localUv - clampedUv) * pc.rect.zw;
    return (atlasDistance / atlas_pixels_per_screen_pixel(atlasPixelsPerScreenPixel)) - length(outsidePixels);
}

static inline __attribute__((always_inline))
float atlas_sdf_alpha(thread const float2& localUv, thread const float& expansionPixels, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float2 param_var_localUv = localUv;
    float _distance = atlas_signed_distance_pixels(param_var_localUv, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel) + expansionPixels;
    float edgeSoftness = 0.7200000286102294921875;
    return smoothstep(-edgeSoftness, edgeSoftness, _distance);
}

static inline __attribute__((always_inline))
float pseudo_glyph_sdf(thread const float2& uv, thread Renderer2DConstants& pc)
{
    float glyphCount = precise::max(1.0, floor(pc.rect.z / precise::max(pc.rect.w * 0.519999980926513671875, 1.0)));
    float2 cell = float2(fract(uv.x * glyphCount), uv.y);
    float stem = abs(cell.x - 0.2800000011920928955078125) - 0.07500000298023223876953125;
    float2 bowlPos = (cell - float2(0.519999980926513671875)) * float2(1.14999997615814208984375, 0.89999997615814208984375);
    float bowl = abs(length(bowlPos) - 0.2800000011920928955078125) - 0.054999999701976776123046875;
    float cap = abs(cell.y - 0.23999999463558197021484375) - 0.054999999701976776123046875;
    float sdf = precise::min(precise::min(stem, bowl), cap);
    return sdf * pc.rect.w;
}

static inline __attribute__((always_inline))
float median(thread const float& r, thread const float& g, thread const float& b)
{
    return precise::max(precise::min(r, g), precise::min(precise::max(r, g), b));
}

static inline __attribute__((always_inline))
float msdf_alpha(thread const float2& uv, thread const float& offset, thread Renderer2DConstants& pc)
{
    float2 param_var_uv = uv;
    float sdf = pseudo_glyph_sdf(param_var_uv, pc) - offset;
    float pxRange = precise::max(pc.effect0.x, 1.0);
    float3 msdf = float3(0.5 - (sdf / pxRange));
    float param_var_r = msdf.x;
    float param_var_g = msdf.y;
    float param_var_b = msdf.z;
    float signedDistance = median(param_var_r, param_var_g, param_var_b) - 0.5;
    return fast::clamp((signedDistance * pxRange) + 0.5, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float glyph_alpha(thread const float2& localUv, thread const bool& atlasText, thread const float& expansionPixels, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    if (atlasText)
    {
        float2 param_var_localUv = localUv;
        float param_var_expansionPixels = expansionPixels;
        return atlas_sdf_alpha(param_var_localUv, param_var_expansionPixels, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    }
    bool temp_var_logical = true;
    if (!(localUv.x < 0.0))
    {
        temp_var_logical = localUv.y < 0.0;
    }
    bool temp_var_logical_1 = true;
    if (!temp_var_logical)
    {
        temp_var_logical_1 = localUv.x > 1.0;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = localUv.y > 1.0;
    }
    if (temp_var_logical_2)
    {
        return 0.0;
    }
    float2 param_var_uv = localUv;
    float param_var_offset = -expansionPixels;
    return msdf_alpha(param_var_uv, param_var_offset, pc);
}

static inline __attribute__((always_inline))
float pseudo_signed_distance_pixels(thread const float2& localUv, thread Renderer2DConstants& pc)
{
    float2 clampedUv = fast::clamp(localUv, float2(0.0), float2(1.0));
    float2 outsidePixels = (localUv - clampedUv) * pc.rect.zw;
    float2 param_var_uv = clampedUv;
    return (-pseudo_glyph_sdf(param_var_uv, pc)) - length(outsidePixels);
}

static inline __attribute__((always_inline))
float glyph_signed_distance_pixels(thread const float2& localUv, thread const bool& atlasText, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float temp_var_ternary;
    if (atlasText)
    {
        float2 param_var_localUv = localUv;
        temp_var_ternary = atlas_signed_distance_pixels(param_var_localUv, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    }
    else
    {
        float2 param_var_localUv_1 = localUv;
        temp_var_ternary = pseudo_signed_distance_pixels(param_var_localUv_1, pc);
    }
    return temp_var_ternary;
}

static inline __attribute__((always_inline))
float atlas_boundary_fade(thread const float2& localUv, thread const bool& atlasText, thread const float& radiusPixels, thread Renderer2DConstants& pc, thread float& atlasPixelsPerScreenPixel)
{
    if (!atlasText)
    {
        return 1.0;
    }
    if (radiusPixels > 0.5)
    {
        float2 outsideUv = precise::max(precise::max(-localUv, localUv - float2(1.0)), float2(0.0));
        float outsidePixels = length(outsideUv * pc.rect.zw);
        return 1.0 - smoothstep(precise::max(radiusPixels * 0.7799999713897705078125, 1.0), radiusPixels + 1.0, outsidePixels);
    }
    float2 edgePixels = precise::min(localUv, float2(1.0) - localUv) * pc.rect.zw;
    float edgeDistance = precise::min(edgePixels.x, edgePixels.y);
    float rangeScreen = precise::max(pc.effect0.x / atlas_pixels_per_screen_pixel(atlasPixelsPerScreenPixel), 1.0);
    float fadeWidth = fast::clamp(precise::min(precise::max(radiusPixels, 1.0) * 0.3499999940395355224609375, rangeScreen * 0.2199999988079071044921875), 1.0, 10.0);
    return smoothstep(0.0, fadeWidth, edgeDistance);
}

static inline __attribute__((always_inline))
float blurred_glyph_alpha(thread const float2& localUv, thread const bool& atlasText, thread const float& radiusPixels, thread const float& expansionPixels, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float radius = precise::max(radiusPixels, 0.0);
    if (radius <= 0.5)
    {
        float2 param_var_localUv = localUv;
        bool param_var_atlasText = atlasText;
        float param_var_expansionPixels = expansionPixels;
        return glyph_alpha(param_var_localUv, param_var_atlasText, param_var_expansionPixels, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    }
    float2 param_var_localUv_1 = localUv;
    bool param_var_atlasText_1 = atlasText;
    float _distance = glyph_signed_distance_pixels(param_var_localUv_1, param_var_atlasText_1, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel) + expansionPixels;
    float outsideDistance = precise::max(-_distance, 0.0);
    float sigma = precise::max(radius * 0.4600000083446502685546875, 0.75);
    float gaussian = exp((-(outsideDistance * outsideDistance)) / ((2.0 * sigma) * sigma));
    float cutoff = 1.0 - smoothstep(precise::max(radius * 0.449999988079071044921875, 0.0), radius + 1.0, outsideDistance);
    float insideCoverage = smoothstep(-0.7200000286102294921875, 0.7200000286102294921875, _distance);
    float coverage = precise::max(insideCoverage, gaussian * cutoff);
    float2 param_var_localUv_2 = localUv;
    bool param_var_atlasText_2 = atlasText;
    float param_var_radiusPixels = radius;
    return fast::clamp(coverage * atlas_boundary_fade(param_var_localUv_2, param_var_atlasText_2, param_var_radiusPixels, pc, atlasPixelsPerScreenPixel), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float shadow_alpha(thread const float2& localUv, thread const bool& atlasText, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float2 param_var_localUv = localUv;
    bool param_var_atlasText = atlasText;
    float param_var_radiusPixels = pc.effect1.z;
    float param_var_expansionPixels = glyph_weight_expansion_pixels(pc);
    return blurred_glyph_alpha(param_var_localUv, param_var_atlasText, param_var_radiusPixels, param_var_expansionPixels, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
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
float4 fill_color(thread const float2& uv, thread Renderer2DConstants& pc)
{
    if ((pc.data.y & 1u) == 0u)
    {
        return pc.color0;
    }
    if ((pc.data.y & 256u) != 0u)
    {
        float t = fast::clamp((uv.x * 0.800000011920928955078125) + (uv.y * 0.20000000298023223876953125), 0.0, 1.0);
        return mix(pc.color0, pc.color1, float4(t));
    }
    float2 a = pc.uvRect.xy;
    float2 b = pc.uvRect.zw;
    float2 axis = b - a;
    float denom = precise::max(dot(axis, axis), 9.9999997473787516355514526367188e-05);
    float t_1 = fast::clamp(dot(uv - a, axis) / denom, 0.0, 1.0);
    return mix(pc.color0, pc.color1, float4(t_1));
}

static inline __attribute__((always_inline))
float4 shade_text_sample(thread const float2& samplePoint, thread const bool& atlasText, thread const bool& renderUnderlay, thread const bool& renderForeground, thread const bool& renderGlow, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float2 uv = (samplePoint - pc.rect.xy) / precise::max(pc.rect.zw, float2(1.0));
    if ((pc.data.y & 1024u) != 0u)
    {
        if (!renderForeground)
        {
            return float4(0.0);
        }
        float2 param_var_localUv = uv;
        float4 colour = sample_colour_glyph(param_var_localUv, fontAtlas, pc);
        float2 param_var_pixel = samplePoint;
        float2 param_var_samplePoint = samplePoint;
        colour.w *= (((pc.color0.w * pc.effect0.w) * inherited_shape_mask_alpha(param_var_pixel, pc)) * text_edge_fade_alpha(param_var_samplePoint, pc));
        return colour;
    }
    float fillAlpha = 0.0;
    float outlineAlpha = 0.0;
    float weightExpansion = glyph_weight_expansion_pixels(pc);
    bool temp_var_logical = true;
    if (!renderForeground)
    {
        temp_var_logical = renderGlow;
    }
    if (temp_var_logical)
    {
        float temp_var_ternary;
        if (atlasText)
        {
            float2 param_var_localUv_1 = uv;
            float param_var_expansionPixels = weightExpansion;
            temp_var_ternary = atlas_sdf_alpha(param_var_localUv_1, param_var_expansionPixels, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
        }
        else
        {
            float2 param_var_uv = fast::clamp(uv, float2(0.0), float2(1.0));
            float param_var_offset = -weightExpansion;
            temp_var_ternary = msdf_alpha(param_var_uv, param_var_offset, pc);
        }
        fillAlpha = temp_var_ternary;
        if ((pc.data.y & 2u) != 0u)
        {
            float outlineExpansion = weightExpansion + pc.effect0.y;
            float temp_var_ternary_1;
            if (atlasText)
            {
                float2 param_var_localUv_2 = uv;
                float param_var_expansionPixels_1 = outlineExpansion;
                temp_var_ternary_1 = atlas_sdf_alpha(param_var_localUv_2, param_var_expansionPixels_1, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
            }
            else
            {
                float2 param_var_uv_1 = fast::clamp(uv, float2(0.0), float2(1.0));
                float param_var_offset_1 = -outlineExpansion;
                temp_var_ternary_1 = msdf_alpha(param_var_uv_1, param_var_offset_1, pc);
            }
            float outlineCoverage = temp_var_ternary_1;
            outlineAlpha = precise::max(outlineCoverage - fillAlpha, 0.0);
        }
    }
    float4 src = float4(0.0);
    bool temp_var_logical_1 = false;
    if (renderUnderlay)
    {
        temp_var_logical_1 = (pc.data.y & 8u) != 0u;
    }
    if (temp_var_logical_1)
    {
        float2 shadowUv = ((samplePoint - pc.effect1.xy) - pc.rect.xy) / precise::max(pc.rect.zw, float2(1.0));
        float2 param_var_localUv_3 = shadowUv;
        bool param_var_atlasText = atlasText;
        float shadowCoverage = shadow_alpha(param_var_localUv_3, param_var_atlasText, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
        float shadowAlpha = ((shadowCoverage * pc.color2.w) * pc.effect0.w) * 0.519999980926513671875;
        float4 param_var_dst = src;
        float4 param_var_src = float4(pc.color2.xyz, shadowAlpha);
        src = blend_over(param_var_dst, param_var_src);
    }
    if (renderGlow)
    {
        float2 param_var_localUv_4 = uv;
        bool param_var_atlasText_1 = atlasText;
        float param_var_radiusPixels = pc.effect0.z;
        float param_var_expansionPixels_2 = weightExpansion;
        float glowCoverage = blurred_glyph_alpha(param_var_localUv_4, param_var_atlasText_1, param_var_radiusPixels, param_var_expansionPixels_2, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
        float glowAlpha = precise::max((glowCoverage - fillAlpha) - outlineAlpha, 0.0) * 0.85000002384185791015625;
        if (glowAlpha > 0.001000000047497451305389404296875)
        {
            float4 param_var_dst_1 = src;
            float4 param_var_src_1 = float4(pc.color2.xyz, (pc.color2.w * glowAlpha) * pc.effect0.w);
            src = blend_over(param_var_dst_1, param_var_src_1);
        }
    }
    if (renderForeground)
    {
        float2 fillUv = fast::clamp(uv, float2(0.0), float2(1.0));
        if (outlineAlpha > 0.001000000047497451305389404296875)
        {
            float4 param_var_dst_2 = src;
            float4 param_var_src_2 = float4(pc.color2.xyz, (pc.color2.w * outlineAlpha) * pc.effect0.w);
            src = blend_over(param_var_dst_2, param_var_src_2);
        }
        float2 param_var_uv_2 = fillUv;
        float4 fillLayer = fill_color(param_var_uv_2, pc);
        fillLayer.w *= (fillAlpha * pc.effect0.w);
        float4 param_var_dst_3 = src;
        float4 param_var_src_3 = fillLayer;
        src = blend_over(param_var_dst_3, param_var_src_3);
    }
    float2 param_var_pixel_1 = samplePoint;
    float2 param_var_samplePoint_1 = samplePoint;
    src.w *= (inherited_shape_mask_alpha(param_var_pixel_1, pc) * text_edge_fade_alpha(param_var_samplePoint_1, pc));
    float4 temp_var_ternary_2;
    if (src.w > 0.001000000047497451305389404296875)
    {
        temp_var_ternary_2 = src;
    }
    else
    {
        temp_var_ternary_2 = float4(0.0);
    }
    return temp_var_ternary_2;
}

static inline __attribute__((always_inline))
float4 resolve_text(thread const float2& pixelCenter, thread const bool& atlasText, thread const bool& renderUnderlay, thread const bool& renderForeground, thread const bool& renderGlow, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float3 premultiplied = float3(0.0);
    float alpha = 0.0;
    for (int y = 0; y < 4; y++)
    {
        for (int x = 0; x < 4; x++)
        {
            float2 offset = ((float2(float(x), float(y)) + float2(0.5)) * 0.25) - float2(0.5);
            float2 param_var_samplePoint = pixelCenter + offset;
            bool param_var_atlasText = atlasText;
            bool param_var_renderUnderlay = renderUnderlay;
            bool param_var_renderForeground = renderForeground;
            bool param_var_renderGlow = renderGlow;
            float4 sampleColor = shade_text_sample(param_var_samplePoint, param_var_atlasText, param_var_renderUnderlay, param_var_renderForeground, param_var_renderGlow, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
            premultiplied += (sampleColor.xyz * sampleColor.w);
            alpha += sampleColor.w;
        }
    }
    premultiplied *= 0.0625;
    alpha *= 0.0625;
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
void accumulate_text_sample(thread const float2& samplePoint, thread const float& weight, thread const bool& atlasText, thread const bool& renderUnderlay, thread const bool& renderForeground, thread const bool& renderGlow, thread float3& premultiplied, thread float& alpha, thread float& weightSum, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float2 param_var_samplePoint = samplePoint;
    bool param_var_atlasText = atlasText;
    bool param_var_renderUnderlay = renderUnderlay;
    bool param_var_renderForeground = renderForeground;
    bool param_var_renderGlow = renderGlow;
    float4 sampleColor = shade_text_sample(param_var_samplePoint, param_var_atlasText, param_var_renderUnderlay, param_var_renderForeground, param_var_renderGlow, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    premultiplied += ((sampleColor.xyz * sampleColor.w) * weight);
    alpha += (sampleColor.w * weight);
    weightSum += weight;
}

static inline __attribute__((always_inline))
float4 resolve_blurred_text(thread const float2& pixelCenter, thread const bool& atlasText, thread const bool& renderUnderlay, thread const bool& renderForeground, thread const bool& renderGlow, texture2d<float> fontAtlas, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    float radius = fast::clamp(pc.effect1.w, 0.0, 40.0);
    bool temp_var_logical = true;
    if (!((pc.data.y & 32u) == 0u))
    {
        temp_var_logical = radius <= 0.5;
    }
    if (temp_var_logical)
    {
        float2 param_var_pixelCenter = pixelCenter;
        bool param_var_atlasText = atlasText;
        bool param_var_renderUnderlay = renderUnderlay;
        bool param_var_renderForeground = renderForeground;
        bool param_var_renderGlow = renderGlow;
        return resolve_text(param_var_pixelCenter, param_var_atlasText, param_var_renderUnderlay, param_var_renderForeground, param_var_renderGlow, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    }
    float3 premultiplied = float3(0.0);
    float alpha = 0.0;
    float weightSum = 0.0;
    float nearRadius = radius * 0.319999992847442626953125;
    float midRadius = radius * 0.579999983310699462890625;
    float farRadius = radius * 0.87999999523162841796875;
    float2 param_var_samplePoint = pixelCenter;
    float param_var_weight = 0.180000007152557373046875;
    bool param_var_atlasText_1 = atlasText;
    bool param_var_renderUnderlay_1 = renderUnderlay;
    bool param_var_renderForeground_1 = renderForeground;
    bool param_var_renderGlow_1 = renderGlow;
    accumulate_text_sample(param_var_samplePoint, param_var_weight, param_var_atlasText_1, param_var_renderUnderlay_1, param_var_renderForeground_1, param_var_renderGlow_1, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_1 = pixelCenter + float2(nearRadius, 0.0);
    float param_var_weight_1 = 0.100000001490116119384765625;
    bool param_var_atlasText_2 = atlasText;
    bool param_var_renderUnderlay_2 = renderUnderlay;
    bool param_var_renderForeground_2 = renderForeground;
    bool param_var_renderGlow_2 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_1, param_var_weight_1, param_var_atlasText_2, param_var_renderUnderlay_2, param_var_renderForeground_2, param_var_renderGlow_2, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_2 = pixelCenter + float2(-nearRadius, 0.0);
    float param_var_weight_2 = 0.100000001490116119384765625;
    bool param_var_atlasText_3 = atlasText;
    bool param_var_renderUnderlay_3 = renderUnderlay;
    bool param_var_renderForeground_3 = renderForeground;
    bool param_var_renderGlow_3 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_2, param_var_weight_2, param_var_atlasText_3, param_var_renderUnderlay_3, param_var_renderForeground_3, param_var_renderGlow_3, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_3 = pixelCenter + float2(0.0, nearRadius);
    float param_var_weight_3 = 0.100000001490116119384765625;
    bool param_var_atlasText_4 = atlasText;
    bool param_var_renderUnderlay_4 = renderUnderlay;
    bool param_var_renderForeground_4 = renderForeground;
    bool param_var_renderGlow_4 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_3, param_var_weight_3, param_var_atlasText_4, param_var_renderUnderlay_4, param_var_renderForeground_4, param_var_renderGlow_4, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_4 = pixelCenter + float2(0.0, -nearRadius);
    float param_var_weight_4 = 0.100000001490116119384765625;
    bool param_var_atlasText_5 = atlasText;
    bool param_var_renderUnderlay_5 = renderUnderlay;
    bool param_var_renderForeground_5 = renderForeground;
    bool param_var_renderGlow_5 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_4, param_var_weight_4, param_var_atlasText_5, param_var_renderUnderlay_5, param_var_renderForeground_5, param_var_renderGlow_5, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_5 = pixelCenter + float2(midRadius, midRadius);
    float param_var_weight_5 = 0.070000000298023223876953125;
    bool param_var_atlasText_6 = atlasText;
    bool param_var_renderUnderlay_6 = renderUnderlay;
    bool param_var_renderForeground_6 = renderForeground;
    bool param_var_renderGlow_6 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_5, param_var_weight_5, param_var_atlasText_6, param_var_renderUnderlay_6, param_var_renderForeground_6, param_var_renderGlow_6, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_6 = pixelCenter + float2(-midRadius, midRadius);
    float param_var_weight_6 = 0.070000000298023223876953125;
    bool param_var_atlasText_7 = atlasText;
    bool param_var_renderUnderlay_7 = renderUnderlay;
    bool param_var_renderForeground_7 = renderForeground;
    bool param_var_renderGlow_7 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_6, param_var_weight_6, param_var_atlasText_7, param_var_renderUnderlay_7, param_var_renderForeground_7, param_var_renderGlow_7, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_7 = pixelCenter + float2(midRadius, -midRadius);
    float param_var_weight_7 = 0.070000000298023223876953125;
    bool param_var_atlasText_8 = atlasText;
    bool param_var_renderUnderlay_8 = renderUnderlay;
    bool param_var_renderForeground_8 = renderForeground;
    bool param_var_renderGlow_8 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_7, param_var_weight_7, param_var_atlasText_8, param_var_renderUnderlay_8, param_var_renderForeground_8, param_var_renderGlow_8, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_8 = pixelCenter + float2(-midRadius, -midRadius);
    float param_var_weight_8 = 0.070000000298023223876953125;
    bool param_var_atlasText_9 = atlasText;
    bool param_var_renderUnderlay_9 = renderUnderlay;
    bool param_var_renderForeground_9 = renderForeground;
    bool param_var_renderGlow_9 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_8, param_var_weight_8, param_var_atlasText_9, param_var_renderUnderlay_9, param_var_renderForeground_9, param_var_renderGlow_9, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_9 = pixelCenter + float2(farRadius, 0.0);
    float param_var_weight_9 = 0.0350000001490116119384765625;
    bool param_var_atlasText_10 = atlasText;
    bool param_var_renderUnderlay_10 = renderUnderlay;
    bool param_var_renderForeground_10 = renderForeground;
    bool param_var_renderGlow_10 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_9, param_var_weight_9, param_var_atlasText_10, param_var_renderUnderlay_10, param_var_renderForeground_10, param_var_renderGlow_10, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_10 = pixelCenter + float2(-farRadius, 0.0);
    float param_var_weight_10 = 0.0350000001490116119384765625;
    bool param_var_atlasText_11 = atlasText;
    bool param_var_renderUnderlay_11 = renderUnderlay;
    bool param_var_renderForeground_11 = renderForeground;
    bool param_var_renderGlow_11 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_10, param_var_weight_10, param_var_atlasText_11, param_var_renderUnderlay_11, param_var_renderForeground_11, param_var_renderGlow_11, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_11 = pixelCenter + float2(0.0, farRadius);
    float param_var_weight_11 = 0.0350000001490116119384765625;
    bool param_var_atlasText_12 = atlasText;
    bool param_var_renderUnderlay_12 = renderUnderlay;
    bool param_var_renderForeground_12 = renderForeground;
    bool param_var_renderGlow_12 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_11, param_var_weight_11, param_var_atlasText_12, param_var_renderUnderlay_12, param_var_renderForeground_12, param_var_renderGlow_12, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
    float2 param_var_samplePoint_12 = pixelCenter + float2(0.0, -farRadius);
    float param_var_weight_12 = 0.0350000001490116119384765625;
    bool param_var_atlasText_13 = atlasText;
    bool param_var_renderUnderlay_13 = renderUnderlay;
    bool param_var_renderForeground_13 = renderForeground;
    bool param_var_renderGlow_13 = renderGlow;
    accumulate_text_sample(param_var_samplePoint_12, param_var_weight_12, param_var_atlasText_13, param_var_renderUnderlay_13, param_var_renderForeground_13, param_var_renderGlow_13, premultiplied, alpha, weightSum, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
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
void src_main(thread const uint3& dispatchThread, texture2d<float, access::read_write> colorBuffer, texture2d<float> fontAtlas, const device type_StructuredBuffer_Renderer2DConstants& glyphs, thread Renderer2DConstants& pc, thread int2& atlasDimensions, thread float& atlasPixelsPerScreenPixel)
{
    Renderer2DConstants _188;
    _188.rect = glyphs._m0[dispatchThread.z].rect;
    _188.uvRect = glyphs._m0[dispatchThread.z].uvRect;
    _188.color0 = glyphs._m0[dispatchThread.z].color0;
    _188.color1 = glyphs._m0[dispatchThread.z].color1;
    _188.color2 = glyphs._m0[dispatchThread.z].color2;
    _188.effect0 = glyphs._m0[dispatchThread.z].effect0;
    _188.effect1 = glyphs._m0[dispatchThread.z].effect1;
    _188.data = glyphs._m0[dispatchThread.z].data;
    pc = _188;
    int2 localPixel = int2(dispatchThread.xy);
    int2 exactExtent = dispatch_extent(pc);
    bool temp_var_logical = true;
    if (!(localPixel.x >= exactExtent.x))
    {
        temp_var_logical = localPixel.y >= exactExtent.y;
    }
    if (temp_var_logical)
    {
        return;
    }
    int2 pixel = dispatch_origin(pc) + localPixel;
    uint2 _216 = uint2(colorBuffer.get_width(), colorBuffer.get_height());
    uint2 screenSizeDimensions;
    screenSizeDimensions.x = _216.x;
    screenSizeDimensions.y = _216.y;
    int2 screenSize = int2(screenSizeDimensions);
    bool temp_var_logical_1 = true;
    if (!(pixel.x < 0))
    {
        temp_var_logical_1 = pixel.y < 0;
    }
    bool temp_var_logical_2 = true;
    if (!temp_var_logical_1)
    {
        temp_var_logical_2 = pixel.x >= screenSize.x;
    }
    bool temp_var_logical_3 = true;
    if (!temp_var_logical_2)
    {
        temp_var_logical_3 = pixel.y >= screenSize.y;
    }
    if (temp_var_logical_3)
    {
        return;
    }
    float2 p = float2(pixel) + float2(0.5);
    float glyphPad = precise::max(precise::max(pc.effect0.y, pc.effect0.z), pc.effect1.w);
    float shadowPad = precise::max(abs(pc.effect1.x), abs(pc.effect1.y)) + precise::max(pc.effect1.z, 0.0);
    float pad = precise::max(glyphPad, shadowPad) + 2.0;
    float samplePad = pad + 1.0;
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
    if (temp_var_logical_6)
    {
        return;
    }
    bool atlasText = (pc.data.y & 256u) != 0u;
    if (atlasText)
    {
        uint2 _353 = uint2(fontAtlas.get_width(), fontAtlas.get_height());
        uint2 packedSizeDimensions;
        packedSizeDimensions.x = _353.x;
        packedSizeDimensions.y = _353.y;
        int2 packedSize = int2(packedSizeDimensions);
        atlasDimensions = int2(packedSize.x * 4, packedSize.y);
        float2 glyphAtlasSize = precise::max((pc.uvRect.zw - pc.uvRect.xy) * float2(atlasDimensions), float2(1.0));
        float2 atlasPerScreen = glyphAtlasSize / precise::max(pc.rect.zw, float2(1.0));
        atlasPixelsPerScreenPixel = precise::max(precise::min(atlasPerScreen.x, atlasPerScreen.y), 0.001000000047497451305389404296875);
    }
    uint textPass = pc.data.z & 3u;
    bool temp_var_logical_7 = true;
    if (!(textPass == 0u))
    {
        temp_var_logical_7 = textPass == 1u;
    }
    bool renderUnderlay = temp_var_logical_7;
    bool temp_var_logical_8 = true;
    if (!(textPass == 0u))
    {
        temp_var_logical_8 = textPass == 2u;
    }
    bool renderForeground = temp_var_logical_8;
    bool temp_var_logical_9 = false;
    if (renderUnderlay)
    {
        temp_var_logical_9 = (pc.data.y & 16u) != 0u;
    }
    bool renderGlow = temp_var_logical_9;
    float2 param_var_pixelCenter = p;
    bool param_var_atlasText = atlasText;
    bool param_var_renderUnderlay = renderUnderlay;
    bool param_var_renderForeground = renderForeground;
    bool param_var_renderGlow = renderGlow;
    float4 src = resolve_blurred_text(param_var_pixelCenter, param_var_atlasText, param_var_renderUnderlay, param_var_renderForeground, param_var_renderGlow, fontAtlas, pc, atlasDimensions, atlasPixelsPerScreenPixel);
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

kernel void text_msdf_batch_comp(const device type_StructuredBuffer_Renderer2DConstants& glyphs [[buffer(0)]], texture2d<float> fontAtlas [[texture(0)]], texture2d<float, access::read_write> colorBuffer [[texture(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    Renderer2DConstants pc = Renderer2DConstants{ float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), uint4(0u) };
    int2 atlasDimensions = int2(0);
    float atlasPixelsPerScreenPixel = 0.0;
    uint3 param_var_dispatchThread = gl_GlobalInvocationID;
    src_main(param_var_dispatchThread, colorBuffer, fontAtlas, glyphs, pc, atlasDimensions, atlasPixelsPerScreenPixel);
}
