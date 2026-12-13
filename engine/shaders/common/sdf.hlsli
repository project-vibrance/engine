// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef VIBRANCE_SDF_HLSLI
#define VIBRANCE_SDF_HLSLI

float sd_box(float2 p, float2 halfSize) {
    float2 q = abs(p) - halfSize;
    return length(max(q, (float2)(0.0))) + min(max(q.x, q.y), 0.0);
}

float sd_rounded_box(float2 p, float2 halfSize, float radius) {
    float2 q = abs(p) - max(halfSize - (float2)(radius), (float2)(0.0));
    return length(max(q, (float2)(0.0))) + min(max(q.x, q.y), 0.0) - radius;
}

float corner_radius_for(float2 p, float4 radii) {
    if (p.y < 0.0) {
        return p.x < 0.0 ? radii.x : radii.y;
    }
    return p.x < 0.0 ? radii.w : radii.z;
}

float sd_rounded_box_corners(float2 p, float2 halfSize, float4 radii) {
    float radius = clamp(corner_radius_for(p, radii), 0.0, min(halfSize.x, halfSize.y));
    return sd_rounded_box(p, halfSize, radius);
}

float sd_squircle_box(float2 p, float2 halfSize, float radius, float amount, float power) {
    float safeRadius = clamp(radius, 0.0, min(halfSize.x, halfSize.y));
    float2 q = abs(p) - max(halfSize - (float2)(safeRadius), (float2)(0.0));
    float2 outside = max(q, (float2)(0.0));
    float roundedNorm = length(outside);
    if (amount <= 0.0)
        return roundedNorm + min(max(q.x, q.y), 0.0) - safeRadius;
    float cornerPower = lerp(2.0, clamp(power, 2.0, 5.0), clamp(amount, 0.0, 1.0));
    float squircleNorm = (outside.x == 0.0 || outside.y == 0.0)
        ? outside.x + outside.y
        : pow(pow(outside.x, cornerPower) + pow(outside.y, cornerPower), 1.0 / cornerPower);
    return lerp(roundedNorm, squircleNorm, clamp(amount, 0.0, 1.0)) + min(max(q.x, q.y), 0.0) - safeRadius;
}

float sd_squircle_box_corners(float2 p, float2 halfSize, float4 radii, float amount, float power) {
    float safeRadius = clamp(corner_radius_for(p, radii), 0.0, min(halfSize.x, halfSize.y));
    float2 q = abs(p) - max(halfSize - (float2)(safeRadius), (float2)(0.0));
    float2 outside = max(q, (float2)(0.0));
    float roundedNorm = length(outside);
    if (amount <= 0.0)
        return roundedNorm + min(max(q.x, q.y), 0.0) - safeRadius;
    float cornerPower = lerp(2.0, clamp(power, 2.0, 5.0), clamp(amount, 0.0, 1.0));
    float squircleNorm = (outside.x == 0.0 || outside.y == 0.0)
        ? outside.x + outside.y
        : pow(pow(outside.x, cornerPower) + pow(outside.y, cornerPower), 1.0 / cornerPower);
    return lerp(roundedNorm, squircleNorm, clamp(amount, 0.0, 1.0)) + min(max(q.x, q.y), 0.0) - safeRadius;
}

#endif
