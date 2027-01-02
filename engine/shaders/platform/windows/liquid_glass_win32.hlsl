// Copyright 2026 59xa
// Portions Copyright (c) 2026 luckyelysia
// SPDX-License-Identifier: Apache-2.0 AND MIT

// Squircle geometry and analytical corner normals are adapted from
// LiquidGlassWinUI (MIT; see engine/licences/liquid-glass-winui.txt).
Texture2D sharpBackdrop : register(t0);
#include "../../common/liquid_optics.hlsli"
#include "../../common/sdf.hlsli"
Texture2D blurredBackdrop : register(t1);
SamplerState backdropSampler : register(s0);

struct ContourParameters
{
    float4 rect;
    float4 radii;
    float4 params;
    float4 kind;
};

cbuffer LiquidGlassParameters : register(b0)
{
    float2 panelSize;
    float2 backdropTexelSize;
    float cornerRadius;
    float edgeThickness;
    float refractionStrength;
    float dispersionStrength;
    float blurRadius;
    float rimStrength;
    float lightPhase;
    float opacity;
    float cornerExponent;
    float3 tintColour;
    float2 backdropUvOrigin;
    float2 backdropUvScale;
    float4 cornerRadii;
    float squircleAmount;
    float notchAmount;
    float notchDepth;
    float shape;
    float2 panelOrigin;
    float2 drawSize;
    float tintStrength;
    uint contourCount;
    uint hasExclusion;
    uint paintCapGradient;
    float4 capGradient;
    ContourParameters contours[3];
    ContourParameters exclusion;
    float4 viewportRect;
    float4 viewportFade;
};

struct PixelInput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float corner_radius(float2 p, float4 radii)
{
    return p.y < 0.0 ? (p.x < 0.0 ? radii.x : radii.y) :
        (p.x < 0.0 ? radii.w : radii.z);
}

float squircle_distance(float2 p, float2 halfSize, float4 radii,
    float amount, float exponent)
{
    float radius = clamp(corner_radius(p, radii), 0.0,
        min(halfSize.x, halfSize.y));
    float2 q = abs(p) - max(halfSize - radius, 0.0);
    float2 outside = max(q, 0.0);
    float n = lerp(2.0, clamp(exponent, 2.0, 5.0), amount);
    float norm = outside.x + outside.y;


    [branch]
    if (outside.x != 0.0 && outside.y != 0.0)
        norm = pow(pow(outside.x, n) + pow(outside.y, n), 1.0 / n);


    return lerp(length(outside), norm, amount) +
        min(max(q.x, q.y), 0.0) - radius;
}

float liquid_bridge_distance(float2 p, float2 halfSize, float amount)
{
    float radius = max(halfSize.y, 0.5);
    float centreOffset = max(halfSize.x - radius, 0.0);
    float2 source = p - float2(-centreOffset, 0.0);
    float left = length(source) - radius;
    float right = length(p - float2(centreOffset, 0.0)) - radius;
    float centreDistance = centreOffset * 2.0;
    float surfaceGap = max(centreDistance - radius * 2.0, 0.0);
    float easedAmount = smoothstep(0.0, 1.0, saturate(amount));
    float separationFactor = smoothstep(0.0, radius * 0.9, centreDistance);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.9, surfaceGap);
    float neckBand = 1.0 - smoothstep(radius * 0.65, radius, abs(p.y));
    float smoothing = radius * 1.6 * easedAmount * separationFactor *
        proximity * neckBand;
    float distance = min(left, right);
    if (smoothing > 0.001)
    {
        float blend = saturate(0.5 + 0.5 * (right - left) / smoothing);
        distance = lerp(right, left, blend) - smoothing * blend * (1.0 - blend);
    }
    return distance;
}

float notch_distance(float2 p, float2 halfSize, float2 size,
    float4 parameters, float2 kind, float amount)
{
    float notch = saturate(parameters.z);
    float radius = clamp(kind.y, 0.0, min(halfSize.x, halfSize.y));
    float topRadius = radius * saturate(1.0 - notch / 0.85);
    float body = squircle_distance(p, halfSize,
        float4(topRadius, topRadius, radius, radius), max(amount, notch), parameters.y);
    float depth = parameters.w > 0.5 ? parameters.w :
        clamp(size.y * 0.62, 0.0, 92.0);
    float progress = saturate((notch - 0.85) / 0.15);
    float flareTarget = clamp(depth * 0.18, 0.0, halfSize.y);
    float flareT = saturate(halfSize.y / max(flareTarget, 0.001)) * progress;
    float flare = flareTarget * flareT * flareT;
    if (flare <= 0.05) return body;
    float2 topCentre = float2(0.0, -halfSize.y + flare * 0.5);
    float topBar = sd_box(p - topCentre,
        float2(halfSize.x + flare, flare * 0.5));
    float leftCutout = length(p - float2(-halfSize.x - flare,
        -halfSize.y + flare)) - flare;
    float rightCutout = length(p - float2(halfSize.x + flare,
        -halfSize.y + flare)) - flare;
    return min(body, max(topBar, max(-leftCutout, -rightCutout)));
}




float shape_distance(float2 pixelPosition, float2 size, float4 radii,
    float4 parameters, float2 kind)
{
    float2 halfSize = max(size * 0.5, 0.5);
    float2 p = pixelPosition - halfSize;
    float distance = 0.0;
    [branch]
    if (kind.x > 4.5)
        distance = liquid_bridge_distance(p, halfSize, parameters.z);
    else
    {
        [branch]
        if (kind.x < 0.5)
            distance = sd_box(p, halfSize);
        else
        {
            [branch]
            if (kind.x > 1.5 && kind.x < 2.5)
                distance = (length(p / halfSize) - 1.0) * min(halfSize.x, halfSize.y);
            else
            {
                float amount = kind.x > 2.5 ? saturate(parameters.x) : 0.0;
                [branch]
                if (kind.x < 3.5 || parameters.z <= 0.01)
                    distance = squircle_distance(p, halfSize, radii, amount, parameters.y);
                else
                    distance = notch_distance(p, halfSize, size, parameters, kind, amount);
            }
        }
    }
    return distance;
}

float contour_distance(float2 pixelPosition, ContourParameters contour)
{
    float2 localPosition = pixelPosition - contour.rect.xy;
    float distance = shape_distance(localPosition, contour.rect.zw,
        contour.radii, contour.params, contour.kind.xy);
    if (contour.kind.x > 4.5)
    {

        float2 halfSize = max(contour.rect.zw * 0.5, 0.5);
        distance = max(distance, sd_box(localPosition - halfSize, halfSize));
    }
    return distance;
}

float rounded_box_distance(float2 pixelPosition)
{
    float distance = 1e20;
    if (contourCount == 0)
    {
        distance = shape_distance(pixelPosition, panelSize, cornerRadii,
            float4(squircleAmount, cornerExponent, notchAmount, notchDepth),
            float2(shape, cornerRadius));
    }
    else
    {
        [unroll]
        for (uint index = 0; index < 3; ++index)
            if (index < contourCount)
                distance = min(distance, contour_distance(pixelPosition, contours[index]));
    }
    return distance;
}

float4 local_lens(float2 pixelPosition)
{
    if (contourCount == 0)
        return float4(panelSize, edgeThickness, refractionStrength);
    float2 size = 0.0;
    float edge = 0.0;
    float depth = 0.0;
    float total = 0.0;
    float nearest = rounded_box_distance(pixelPosition);
    [unroll]
    for (uint index = 0; index < 3; ++index)
    {
        if (index < contourCount)
        {
            ContourParameters contour = contours[index];
            float weight = exp((nearest - contour_distance(pixelPosition, contour)) * 0.125);
            size += contour.rect.zw * weight;
            edge += contour.kind.z * weight;
            depth += contour.kind.w * weight;
            total += weight;
        }
    }
    total = max(total, 0.0001);
    return float4(size, edge, depth) / total;
}

float2 surface_normal(float2 pixelPosition)
{



    float2 normal = float2(
        rounded_box_distance(pixelPosition + float2(0.5, 0.0)) -
        rounded_box_distance(pixelPosition - float2(0.5, 0.0)),
        rounded_box_distance(pixelPosition + float2(0.0, 0.5)) -
        rounded_box_distance(pixelPosition - float2(0.0, 0.5)));
    if (dot(normal, normal) < 0.0001)
    {
        normal = float2(0.0, -1.0);
    }
    return normal * rsqrt(max(dot(normal, normal), 0.0001));
}

float3 sample_glass(float2 uv, float2 normal, float footprint, float diffusion)
{
    float3 result = 0.0;
    [branch] if (diffusion <= 0.0 && footprint <= 1.0)
        result = sharpBackdrop.SampleLevel(backdropSampler, uv, 0.0).rgb;
    else
    {
        float3 wide = 0.0;
        [branch] if (diffusion > 0.0)
            wide = blurredBackdrop.SampleLevel(backdropSampler, uv, 0.0).rgb;
        result = wide;
        [branch] if (diffusion < 0.999)
        {
            float2 along = diffusion > 0.0 ? float2(-normal.y, normal.x) * 0.5 : float2(0.0, 0.0);
            float3 detail = 0.0;
            [unroll] for (int tap = 0; tap < 4; ++tap)
                detail += sharpBackdrop.SampleLevel(backdropSampler,
                    uv + (normal * ((float(tap) - 1.5) * 0.25 * footprint) +
                        along * float(tap % 2 * 2 - 1)) * backdropTexelSize, 0.0).rgb;
            detail *= 0.25;
            if (diffusion > 0.0 && (paintCapGradient & 2u) == 0u)
                detail = lerp(detail, min(detail, wide), 0.70);
            result = lerp(detail, wide, diffusion);
        }
    }
    return result;
}

float4 main(PixelInput input) : SV_Target
{
    float2 pixelPosition = input.uv * drawSize - panelOrigin;
    float viewportOpacity = 1.0;
    if (viewportFade.w != 0.0)
    {
        float2 offset = pixelPosition - viewportRect.xy;
        if (offset.x < 0.0 || offset.y < 0.0 || offset.x >= viewportRect.z || offset.y >= viewportRect.w)
            return float4(0.0, 0.0, 0.0, 0.0);
        if (viewportFade.x > 0.0) viewportOpacity = min(viewportOpacity, smoothstep(0.0, viewportFade.x, offset.y));
        if (viewportFade.y > 0.0) viewportOpacity = min(viewportOpacity, smoothstep(0.0, viewportFade.y, viewportRect.w - offset.y));
        viewportOpacity = lerp(saturate(viewportFade.z), 1.0, viewportOpacity);
    }
    float distance = rounded_box_distance(pixelPosition);
    float coverageDistance = distance;
    if (hasExclusion != 0)
        coverageDistance = max(coverageDistance, -contour_distance(pixelPosition, exclusion));
    float coverage = saturate(0.5 - coverageDistance);
    if (coverage <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);

    float capOpacity = 0.0;
    float3 capColour = 0.0;
    if ((paintCapGradient & 1u) != 0)
    {
        float fraction = pixelPosition.y / max(panelSize.y, 1.0);
        float progress = saturate((fraction - capGradient.z) /
            max(capGradient.w - capGradient.z, 0.0001));
        capColour = float3((paintCapGradient >> 8u) & 255u,
            (paintCapGradient >> 16u) & 255u, (paintCapGradient >> 24u) & 255u) / 255.0;
        capOpacity = saturate(lerp(capGradient.x, capGradient.y, progress));
        [branch]
        if (capOpacity == 1.0)
        {


            return float4(capColour, coverage * opacity * viewportOpacity);
        }
    }
    float rimVisibility = 1.0 - capOpacity;
    float4 lens = local_lens(pixelPosition);
    float2 lensSize = lens.xy;
    float lensEdge = lens.z;
    float lensStrength = lens.w;
    float shortSide = min(lensSize.x, lensSize.y);
    float rimWidth = exclusion.kind.z > 0.0 ? exclusion.kind.z : 1.0;
    float clarity = glass_clarity(blurRadius);


    float2 normal = float2(0.0, -1.0);
    [branch]
    if ((glass_lens_band(distance, lensEdge, lensSize.x, lensSize.y, 1.0) > 0.0 &&
            (lensStrength != 0.0 || dispersionStrength != 0.0 || blurRadius > 0.5)) ||
        (distance > -8.0 * rimWidth && rimStrength > 0.0 && rimVisibility > 0.001))
        normal = surface_normal(pixelPosition);
    float band = glass_lens_band(distance, lensEdge, lensSize.x, lensSize.y, normal.x);
    float diffusion = glass_panel_diffusion(blurRadius, band, shortSide, rimWidth);
    float2 lensNormal = normal;
    if (band > 0.0 && contourCount == 0 && (shape < 1.5 || (shape > 2.5 && shape < 3.5) ||
        (shape > 3.5 && shape < 4.5 && notchAmount <= 0.01)))
        glass_corner_normal(pixelPosition.x, pixelPosition.y, panelSize.x, panelSize.y, shape < 0.5 ? 0.0 :
            pixelPosition.x < panelSize.x * 0.5 ?
                (pixelPosition.y < panelSize.y * 0.5 ? cornerRadii.x : cornerRadii.w) :
                (pixelPosition.y < panelSize.y * 0.5 ? cornerRadii.y : cornerRadii.z),
            normal.x, normal.y, lensNormal.x, lensNormal.y);
    float2 lensOffset;
    glass_lens_offset(distance, lensEdge, lensStrength,
        lensNormal.x, lensNormal.y, pixelPosition.x, pixelPosition.y, lensSize.x, lensSize.y,
        lensOffset.x, lensOffset.y);
    float2 backdropUv = backdropUvOrigin + input.uv * backdropUvScale;
    float2 refractedUv = backdropUv + lensOffset * backdropTexelSize;
    float2 opticalNormal = lensNormal;
    float footprint = lensStrength > 0.0 && band > 0.0 ? glass_lens_footprint(
        distance, lensEdge, lensStrength, lensNormal.x, lensNormal.y,
        pixelPosition.x, pixelPosition.y, lensSize.x, lensSize.y) : 1.0;
    float2 dispersion = opticalNormal * min(dispersionStrength, 0.65) * band *
        (1.0 - diffusion * 0.75) * backdropTexelSize;



    float3 centre = sample_glass(refractedUv, opticalNormal, footprint, diffusion);
    float3 refracted = centre;
    [branch]
    if (band > 0.0 && dispersionStrength != 0.0)
    {
        refracted.r = sample_glass(refractedUv + dispersion, opticalNormal, footprint, diffusion).r;
        refracted.b = sample_glass(refractedUv - dispersion, opticalNormal, footprint, diffusion).b;
    }


    float surround = liquid_surround(distance, rimStrength, clarity) * rimVisibility;
    [branch]
    if (surround > 0.0)
    {
        float4 nearby = 0.0;
        float2 tangent = float2(-normal.y, normal.x);
        float outward = min(20.0, shortSide * 0.5);
        [unroll] for (int tap = 0; tap < 6; ++tap)
            nearby += sharpBackdrop.SampleLevel(backdropSampler, backdropUv +
                (normal * outward * (tap < 3 ? 0.6 : 1.4) + tangent * outward * 0.6 * float(tap % 3 - 1)) *
                backdropTexelSize, 0.0);
        refracted = lerp(refracted, nearby.rgb / max(nearby.a, 0.0001), surround * nearby.a / 6.0);
    }
    float3 colour = (paintCapGradient & 2u) == 0u && (lensStrength > 0.0 || blurRadius > 0.5) ?
        liquid_tone(refracted, clarity, glass_panel_tone(shortSide, rimWidth)) : refracted;
    float tintAmount = saturate(tintStrength);



    float rimHighlight = 0.0;
    float rimShade = 0.0;
    [branch]
    if (distance > -8.0 * rimWidth && rimStrength > 0.0 && rimVisibility > 0.001)
    {
        float light = lightPhase < 0.0 ? 1.0 : 0.7 + 0.3 *
            cos(lightPhase + pixelPosition.x / max(panelSize.x, 1.0) * 3.14159265 + normal.y * 0.8);
        glass_rim_response(distance, rimWidth, normal.x, normal.y, rimStrength, light,
            false, rimHighlight, rimShade);
    }
    float3 materialColour = lerp(colour, tintColour, tintAmount);
    if ((paintCapGradient & 1u) != 0)
    {


        materialColour = lerp(materialColour, capColour, capOpacity);
    }
    materialColour *= 1.0 - rimShade * rimVisibility;
    float environment = lerp(0.80, 1.0, smoothstep(0.0, 0.65, dot(refracted, float3(0.2126, 0.7152, 0.0722))));
    materialColour = liquid_highlight(materialColour, rimHighlight * rimVisibility * lerp(1.0, environment, tintAmount), clarity);

    return float4(max(materialColour, 0.0), coverage * opacity * viewportOpacity);
}
