// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "scene_helpers.h"

namespace
{
void record_backdrop_blur(const auto& swapchain, const Renderer2DBatch& batch, bool dynamicSurface,
    bool includeStaticBackdrop, bool includeExternalBackdrop, const auto& dispatch)
{
    const bool liquid = (batch.flags & eRenderer2DStyleLiquidGlass) != 0u;
    const bool dynamicContentOnly = !liquid && dynamicSurface &&
        (batch.flags & eRenderer2DStyleBlurDynamicContentOnly) != 0u;
    const bool clampToClip = !liquid && (batch.flags & eRenderer2DStyleBlurClampToClip) != 0u;
    const DispatchBounds bounds = dynamicContentOnly || clampToClip ?
        make_content_blur_output_dispatch_bounds(swapchain, batch, false) : liquid ?
        make_liquid_output_dispatch_bounds(swapchain, batch, false) :
        make_blur_dispatch_bounds(swapchain, batch, false);
    if (bounds.empty())
    {
        return;
    }



    const DispatchBounds sourceBounds = make_blur_source_dispatch_bounds(swapchain, batch, false, false);

    Renderer2DPushConstants constants = {};
    constants.rect = {
        static_cast<float>(bounds.x),
        static_cast<float>(bounds.y),
        static_cast<float>(bounds.width),
        static_cast<float>(bounds.height)
    };
    constants.data = {
        static_cast<uint32_t>(Renderer2DPrimitive::eClear),
        eRenderer2DStyleClear,
        0u,
        pack_dispatch_origin(bounds.x, bounds.y)
    };
    dispatch(constants, bounds);

    const uint32_t passCount = liquid ? 1u :
        std::max(1u, static_cast<uint32_t>(std::round(std::max(batch.effect0.y, 1.0f))));
    Renderer2DBatch passBatch = batch;
    const float targetOpacity = std::clamp(batch.effect0.w, 0.0f, 1.0f);
    passBatch.effect0.w = passCount > 1u
        ? 1.0f - std::pow(1.0f - targetOpacity, 1.0f / static_cast<float>(passCount))
        : targetOpacity;
    for (uint32_t pass = 0; pass < passCount; ++pass)
    {
        uint32_t passData = liquid ? batch.packedData : pass;
        if (includeStaticBackdrop && !dynamicContentOnly)
        {
            passData |= kBlurUseStaticBackdrop;
        }
        if (includeExternalBackdrop && !dynamicContentOnly)
        {
            passData |= kBlurUseExternalBackdrop;
        }

        constants = make_push_constants(passBatch, passData, sourceBounds.x, sourceBounds.y);
        constants.data.x |= batch.backdropCapColour << 8u;
        constants.data.y |= eRenderer2DStyleBlurHorizontal;
        dispatch(constants, sourceBounds);

        constants = make_push_constants(passBatch, passData, bounds.x, bounds.y);
        constants.data.x |= batch.backdropCapColour << 8u;
        constants.data.y |= eRenderer2DStyleBlurVertical;
        dispatch(constants, bounds);
    }

    const bool paintedGlassOverCache = liquid && includeStaticBackdrop &&
        (batch.flags & eRenderer2DStyleLiquidPaintedSurface) != 0u;
    constants = make_push_constants(batch, paintedGlassOverCache ? kBlurUseStaticBackdrop : 0u,
        bounds.x, bounds.y);
    constants.data.y |= eRenderer2DStyleBlurComposite;
    dispatch(constants, bounds);
}

void record_foreground_blur(const auto& swapchain, const Renderer2DBatch& batch, const auto& dispatch)
{
    const DispatchBounds bounds = make_blur_dispatch_bounds(swapchain, batch, false);
    if (bounds.empty())
    {
        return;
    }


    Renderer2DPushConstants constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
    constants.data.y = eRenderer2DStyleClear;
    constants.data.z = 0u;
    dispatch(constants, bounds, false);

    constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
    constants.data.y |= eRenderer2DStyleBlurHorizontal | eRenderer2DStyleBlurForegroundGroupSource;
    dispatch(constants, bounds, false);

    constants.data.y = eRenderer2DStyleBlurVertical | eRenderer2DStyleBlurForegroundGroupSource;
    dispatch(constants, bounds, false);

    constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
    constants.data.y = eRenderer2DStyleBlurComposite;
    dispatch(constants, bounds, true);
}
}
