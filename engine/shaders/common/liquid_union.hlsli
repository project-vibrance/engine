// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

struct LiquidUnionFields {
    float2 firstSize;
    float2 secondSize;
    float firstRadius;
    float secondRadius;
    float first;
    float second;
    float gap;
};

float liquid_union_width(float encoded) {
    return encoded - 4.0 * floor(encoded * 0.25);
}

float liquid_union_taper(float encoded) {
    return floor(encoded * 0.25) / 128.0;
}

LiquidUnionFields liquid_union_fields(float2 pixel, float4 bounds, float4 first, float4 second) {
    LiquidUnionFields fields;
    float taper = liquid_union_taper(second.z);
    second.z = liquid_union_width(second.z);
    fields.firstSize = first.zw * bounds.zw;
    fields.secondSize = second.zw * bounds.zw;
    float2 firstCentre = bounds.xy + (first.xy + first.zw * 0.5) * bounds.zw;
    float2 secondCentre = bounds.xy + (second.xy + second.zw * 0.5) * bounds.zw;
    fields.firstRadius = min(fields.firstSize.x, fields.firstSize.y) * 0.5;
    float full = min(fields.secondSize.x, fields.secondSize.y) * 0.5;
    fields.secondRadius = lerp(full, min(full, bounds.z * 0.12), smoothstep(0.48, 0.82, second.z));
    fields.first = sd_rounded_box(pixel - firstCentre, fields.firstSize * 0.5, fields.firstRadius);
    float2 local = pixel - secondCentre;
    float facing = firstCentre.y > secondCentre.y ? 1.0 : -1.0;
    float along = clamp(local.y * facing / max(fields.secondSize.y, 0.001) + 0.5, 0.0, 1.0);
    float narrow = 1.0 - taper * along * along;
    local.x /= narrow;
    fields.second = sd_rounded_box(local, fields.secondSize * 0.5, fields.secondRadius) * narrow;
    float2 separation = abs(firstCentre - secondCentre) - (fields.firstSize + fields.secondSize) * 0.5;
    fields.gap = max(separation.x, separation.y);
    return fields;
}

float sd_liquid_union(float2 pixel, float4 bounds, float4 first, float4 second) {
    LiquidUnionFields fields = liquid_union_fields(pixel, bounds, first, second);
    if (fields.firstRadius < 0.25) return fields.second;
    if (fields.secondRadius < 0.25) return fields.first;
    float radius = min(fields.firstRadius, fields.secondRadius);
    float proximity = 1.0 - smoothstep(0.0, radius * 0.32, fields.gap);
    float reach = max(0.01, radius * 2.0 * proximity);
    float blend = max(reach - abs(fields.first - fields.second), 0.0) / reach;
    return min(fields.first, fields.second) - reach * blend * blend * 0.25;
}

float3 liquid_union_lens(float2 pixel, float4 bounds, float4 first, float4 second) {
    LiquidUnionFields fields = liquid_union_fields(pixel, bounds, first, second);
    float3 firstLens = float3(fields.firstSize, fields.firstRadius);
    float3 secondLens = float3(fields.secondSize, fields.secondRadius);
    if (fields.firstRadius < 0.25) return secondLens;
    if (fields.secondRadius < 0.25) return firstLens;
    float reach = max(min(fields.firstRadius, fields.secondRadius), 0.5);
    return lerp(firstLens, secondLens, smoothstep(-reach, reach, fields.first - fields.second));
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
