// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0


#ifndef VIBRANCE_SHADER_IMAGE_HLSLI
#define VIBRANCE_SHADER_IMAGE_HLSLI

#define VIBRANCE_IMAGE_SIZE(surface, name) \
    uint2 name##Dimensions; \
    surface.GetDimensions(name##Dimensions.x, name##Dimensions.y); \
    const int2 name = (int2)name##Dimensions

#endif
