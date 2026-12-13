// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0


#ifndef VIBRANCE_SHADER_BINDINGS_HLSLI
#define VIBRANCE_SHADER_BINDINGS_HLSLI

#ifdef __spirv__
#define VIBRANCE_PUSH_CONSTANT(type, name) [[vk::push_constant]] ConstantBuffer<type> name
#ifdef VIBRANCE_METAL
#define VIBRANCE_IMAGE_FORMAT(format)
#else
#define VIBRANCE_IMAGE_FORMAT(format) [[vk::image_format(format)]]
#endif
#define VIBRANCE_READ_ONLY [[vk::ext_decorate(24)]]
#define VIBRANCE_WRITE_ONLY [[vk::ext_decorate(25)]]
#define VIBRANCE_COMBINED_SAMPLER [[vk::combinedImageSampler]]
#define VIBRANCE_LOCATION(index) [[vk::location(index)]]
#else
#define VIBRANCE_PUSH_CONSTANT(type, name) ConstantBuffer<type> name : register(b0)
#define VIBRANCE_IMAGE_FORMAT(format)
#define VIBRANCE_READ_ONLY
#define VIBRANCE_WRITE_ONLY
#define VIBRANCE_COMBINED_SAMPLER
#define VIBRANCE_LOCATION(index)
#endif

#ifdef VIBRANCE_METAL
#define VIBRANCE_METAL_TEXTURE(index) [[vk::binding(index, 4)]]
#define VIBRANCE_METAL_BUFFER(index) [[vk::binding(index, 5)]]
#else
#define VIBRANCE_METAL_TEXTURE(index)
#define VIBRANCE_METAL_BUFFER(index)
#endif

#if defined(VIBRANCE_DISPATCH_GROUPS)
#ifdef __spirv__
[[vk::ext_builtin_input(24)]] static const uint3 dispatchGroups;
#else
cbuffer DispatchGroups : register(b1)
{
    uint3 dispatchGroups;
}
#endif
#endif

#endif
