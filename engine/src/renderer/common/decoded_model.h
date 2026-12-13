// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/factories/mesh_factory.h>

namespace vibrance::renderer
{
struct DecodedModel
{
    struct Image
    {
        uint32_t width = 0u, height = 0u;
        std::vector<unsigned char> rgba;
    };
    struct Texture
    {
        size_t imageIndex;
        uint32_t minFilter, magFilter, wrapS, wrapT;
    };
    struct Range
    {
        uint32_t firstVertex, vertexCount;
        std::array<size_t, 5> textureIndices;
    };
    std::vector<Vertex> vertices;
    std::vector<Image> images;
    std::vector<Texture> textures;
    std::vector<Range> ranges;
};
DecodedModel decode_model(const std::filesystem::path& path);
}
