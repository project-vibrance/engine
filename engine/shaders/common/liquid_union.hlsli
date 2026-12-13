// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

float sd_liquid_union(float2 pixel, float4 bounds, float4 first, float4 second) {
    float2 firstSize = first.zw * bounds.zw;
    float2 secondSize = second.zw * bounds.zw;
    float2 firstCentre = bounds.xy + (first.xy + first.zw * 0.5) * bounds.zw;
    float2 secondCentre = bounds.xy + (second.xy + second.zw * 0.5) * bounds.zw;
    float firstRadius = min(firstSize.x, firstSize.y) * 0.5;
    float secondRadius = min(secondSize.x, secondSize.y) * 0.5;
    float panelCorner = min(secondRadius, bounds.z * 0.12);
    secondRadius = lerp(secondRadius, panelCorner, smoothstep(0.37, 0.90, second.z));
    float a = sd_rounded_box(pixel - firstCentre, firstSize * 0.5, firstRadius);
    float b = sd_rounded_box(pixel - secondCentre, secondSize * 0.5, secondRadius);
    if (firstRadius < 0.25) return b;
    if (secondRadius < 0.25) return a;
    float2 separation = abs(firstCentre - secondCentre) - (firstSize + secondSize) * 0.5;
    float radius = min(firstRadius, secondRadius);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.32, max(separation.x, separation.y));
    float reach = max(0.01, radius * 2.0 * proximity);
    float blend = max(reach - abs(a - b), 0.0) / reach;
    return min(a, b) - reach * blend * blend * 0.25;
}

float liquid_union_gradient(float y, float4 first, float4 second) {
    float start = first.w > 0.001 ? first.y : second.y;
    float end = first.w > 0.001 ? first.y + first.w : second.y + second.w;
    if (second.w > 0.001) {
        start = min(start, second.y);
        end = max(end, second.y + second.w);
    }
    return clamp((y - start) / max(end - start, 0.001), 0.0, 1.0);
}
