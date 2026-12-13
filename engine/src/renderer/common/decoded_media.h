// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/common/media2d.h>
#include <span>

namespace vibrance::renderer
{
struct DecodedMediaFrameView
{
    uint32_t width = 0u, height = 0u;
    std::span<const unsigned char> rgba;
};

Media2DHandle prepared_media_handle(const PreparedMedia2D& prepared);
DecodedMediaFrameView prepared_media_frame(const PreparedMedia2D& prepared, uint32_t index);
}
