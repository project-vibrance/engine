// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/renderer/vulkan/renderer2d.h>
#include <vibranceUI/renderer/vulkan/renderer3d.h>
#include "../common/scene_recorder.h"
#include "../common/blur_recording.h"
#include <cstring>
namespace {
    void insert_compute_memory_barrier(vk::CommandBuffer commandBuffer)
    {
        vk::MemoryBarrier barrier = {};
        barrier.srcAccessMask = vk::AccessFlagBits::eShaderWrite;
        barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead | vk::AccessFlagBits::eShaderWrite;

        commandBuffer.pipelineBarrier(
            vk::PipelineStageFlagBits::eComputeShader,
            vk::PipelineStageFlagBits::eComputeShader,
            vk::DependencyFlags(),
            barrier,
            nullptr,
            nullptr
        );
    }

    void dispatch_bounds(vk::CommandBuffer commandBuffer, const DispatchBounds& bounds)
    {
        if (!bounds.empty())
        {
            commandBuffer.dispatch(workgroup_count(bounds.width), workgroup_count(bounds.height), 1);
        }
    }

    void push_blur_constants(vk::CommandBuffer commandBuffer, vk::PipelineLayout layout,
        Renderer2DPushConstants constants, const DispatchBounds& bounds)
    {
        constants.data.y = renderer2d_blur_dispatch_flags(constants.data.y, bounds.width, bounds.height);
        commandBuffer.pushConstants(layout, vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    }

    bool bind_pipeline(
        vk::CommandBuffer commandBuffer,
        PipelineType pipelineType,
        std::unordered_map<PipelineType, vk::Pipeline>& pipelines)
    {
        const auto pipelineIt = pipelines.find(pipelineType);
        if (pipelineIt == pipelines.end() || !pipelineIt->second)
        {
            return false;
        }

        commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, pipelineIt->second);
        return true;
    }

    void bind_frame_set(
        vk::CommandBuffer commandBuffer,
        PipelineType pipelineType,
        std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
        std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
        DescriptorScope frameScope = DescriptorScope::eFrame)
    {
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipelineLayouts[pipelineType],
            0, 1, &descriptorSets[frameScope], 0, nullptr);
    }

    void bind_post_set(
        vk::CommandBuffer commandBuffer,
        PipelineType pipelineType,
        std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
        std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
        DescriptorScope postScope = DescriptorScope::ePost)
    {
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipelineLayouts[pipelineType],
            1, 1, &descriptorSets[postScope], 0, nullptr);
    }

    void clear_frame_surface(
        vk::CommandBuffer commandBuffer,
        Swapchain& swapchain,
        std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
        std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
        std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
        DescriptorScope frameScope,
        glm::uvec4 clearRect = glm::uvec4(0u))
    {
        const PipelineType pipelineType = PipelineType::eClear;
        if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
        {
            return;
        }

        bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);
        DispatchBounds bounds = make_full_screen_bounds(swapchain);
        if (clearRect.z > 0u && clearRect.w > 0u)
        {
            const uint32_t x = std::min(clearRect.x, swapchain.extent.width);
            const uint32_t y = std::min(clearRect.y, swapchain.extent.height);
            bounds = {
                x,
                y,
                std::min(clearRect.z, swapchain.extent.width - x),
                std::min(clearRect.w, swapchain.extent.height - y)
            };
        }
        if (bounds.empty())
        {
            return;
        }
        const glm::uvec4 clearConstants { 0u, bounds.x, bounds.y, 0u };
        commandBuffer.pushConstants(
            pipelineLayouts[pipelineType],
            vk::ShaderStageFlagBits::eCompute,
            0u,
            sizeof(clearConstants),
            &clearConstants);
        dispatch_bounds(commandBuffer, bounds);
        insert_compute_memory_barrier(commandBuffer);
    }

    void record_batches(
        vk::CommandBuffer commandBuffer,
        Swapchain& swapchain,
        PipelineType pipelineType,
        std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
        std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
        std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
        const std::vector<Renderer2DBatch>& batches,
        DispatchBoundsMode dispatchMode,
        DescriptorScope frameScope)
    {
        if (batches.empty() || !bind_pipeline(commandBuffer, pipelineType, pipelines))
        {
            return;
        }

        bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);

        for (const Renderer2DBatch& batch : batches)
        {
            const DispatchBounds bounds = make_dispatch_bounds(swapchain, batch, dispatchMode, false);
            if (bounds.empty())
            {
                continue;
            }

            Renderer2DPushConstants constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
            constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, bounds.width, bounds.height);
            commandBuffer.pushConstants(pipelineLayouts[pipelineType],
                vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
            dispatch_bounds(commandBuffer, bounds);
            insert_compute_memory_barrier(commandBuffer);
        }
    }

}

void ShadowPipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const std::vector<Renderer2DBatch>& batches,
    DescriptorScope frameScope) const
{
    record_batches(commandBuffer, swapchain, PipelineType::eShadow2D, pipelines, descriptorSets, pipelineLayouts, batches,
        DispatchBoundsMode::eShadow, frameScope);
}

void ShadowPipeline::record_batch(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch,
    DescriptorScope frameScope,
    bool synchronize) const
{
    if (!bind_pipeline(commandBuffer, PipelineType::eShadow2D, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, PipelineType::eShadow2D, descriptorSets, pipelineLayouts, frameScope);
    const DispatchBounds bounds = make_dispatch_bounds(swapchain, batch, DispatchBoundsMode::eShadow, false);
    if (bounds.empty())
    {
        return;
    }

    Renderer2DPushConstants constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
    constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, bounds.width, bounds.height);
    commandBuffer.pushConstants(pipelineLayouts[PipelineType::eShadow2D],
        vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    dispatch_bounds(commandBuffer, bounds);
    if (synchronize)
    {
        insert_compute_memory_barrier(commandBuffer);
    }
}

void BlurPipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const std::vector<Renderer2DBatch>& batches,
    DescriptorScope frameScope,
    DescriptorScope postScope) const
{
    for (const Renderer2DBatch& batch : batches)
    {
        record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch, frameScope, postScope,
            frameScope == DescriptorScope::eFrame, false);
    }
}

void BlurPipeline::record_batch(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch,
    DescriptorScope frameScope,
    DescriptorScope postScope,
    bool includeStaticBackdrop,
    bool includeExternalBackdrop) const
{
    const PipelineType pipelineType = PipelineType::eBlur2D;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);
    bind_post_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, postScope);

    record_backdrop_blur(swapchain, batch, frameScope == DescriptorScope::eFrame, includeStaticBackdrop,
        includeExternalBackdrop, [&](const auto& constants, const auto& bounds) {
            push_blur_constants(commandBuffer, pipelineLayouts[pipelineType], constants, bounds);
            dispatch_bounds(commandBuffer, bounds);
            insert_compute_memory_barrier(commandBuffer);
        });
}

void BlurPipeline::record_foreground_group(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch) const
{
    constexpr PipelineType pipelineType = PipelineType::eBlur2D;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    bind_post_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, DescriptorScope::ePost);
    record_foreground_blur(swapchain, batch, [&](const auto& constants, const auto& bounds, bool composite) {
        bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts,
            composite ? DescriptorScope::eFrame : DescriptorScope::eForegroundBlur);
        push_blur_constants(commandBuffer, pipelineLayouts[pipelineType], constants, bounds);
        dispatch_bounds(commandBuffer, bounds);
        insert_compute_memory_barrier(commandBuffer);
    });
}

void ShapePipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const std::vector<Renderer2DBatch>& batches,
    DescriptorScope frameScope) const
{
    record_batches(commandBuffer, swapchain, PipelineType::eShape2D, pipelines, descriptorSets, pipelineLayouts, batches,
        DispatchBoundsMode::eShape, frameScope);
}

void ShapePipeline::record_batch(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch,
    DescriptorScope frameScope,
    bool synchronize) const
{
    if (!bind_pipeline(commandBuffer, PipelineType::eShape2D, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, PipelineType::eShape2D, descriptorSets, pipelineLayouts, frameScope);
    const DispatchBounds bounds = make_dispatch_bounds(swapchain, batch, DispatchBoundsMode::eShape, false);
    if (bounds.empty())
    {
        return;
    }

    Renderer2DPushConstants constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
    constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, bounds.width, bounds.height);
    commandBuffer.pushConstants(pipelineLayouts[PipelineType::eShape2D],
        vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    dispatch_bounds(commandBuffer, bounds);
    if (synchronize)
    {
        insert_compute_memory_barrier(commandBuffer);
    }
}

void MediaPipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const std::vector<Renderer2DBatch>& batches,
    std::unordered_map<uint32_t, Media2DAsset>* mediaAssets,
    DescriptorScope frameScope,
    DescriptorScope postScope) const
{
    for (const Renderer2DBatch& batch : batches)
    {
        record_batch(
            commandBuffer,
            swapchain,
            pipelines,
            descriptorSets,
            pipelineLayouts,
            batch,
            mediaAssets,
            frameScope,
            postScope);
    }
}

void MediaPipeline::record_batch(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch,
    std::unordered_map<uint32_t, Media2DAsset>* mediaAssets,
    DescriptorScope frameScope,
    DescriptorScope postScope,
    bool synchronize) const
{
    if (mediaAssets == nullptr || batch.mediaId == 0)
    {
        return;
    }

    const auto mediaIt = mediaAssets->find(batch.mediaId);
    if (mediaIt == mediaAssets->end() || !mediaIt->second.drawable || !mediaIt->second.descriptorSet)
    {
        return;
    }
    const Media2DAsset& asset = mediaIt->second;

    const PipelineType pipelineType = PipelineType::eMedia2D;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    const DispatchBounds bounds = make_dispatch_bounds(swapchain, batch, DispatchBoundsMode::eExact, false);
    if (bounds.empty())
    {
        return;
    }

    bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);
    vk::DescriptorSet mediaSet = asset.descriptorSet;
    if (!asset.frameDescriptorSets.empty())
    {
        const uint32_t frameIndex = std::min<uint32_t>(
            batch.frameIndex,
            static_cast<uint32_t>(asset.frameDescriptorSets.size() - 1u));
        mediaSet = asset.frameDescriptorSets[frameIndex];
    }
    if (!mediaSet)
    {
        return;
    }
    commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, pipelineLayouts[pipelineType],
        1, 1, &mediaSet, 0, nullptr);
    commandBuffer.bindDescriptorSets(
        vk::PipelineBindPoint::eCompute,
        pipelineLayouts[pipelineType],
        2,
        1,
        &descriptorSets[postScope],
        0,
        nullptr);


    const auto make_media_constants = [&] (
        const DispatchBounds& dispatchBounds,
        uint32_t extraFlags) {
        Renderer2DPushConstants constants = make_push_constants(
            batch,
            0u,
            dispatchBounds.x,
            dispatchBounds.y);
        constants.data.y |= extraFlags;
        constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, dispatchBounds.width, dispatchBounds.height);
        return constants;
    };

    const uint32_t blurRadius = static_cast<uint32_t>(
        std::clamp(std::lround(batch.effect0.z), 0l, 32l));
    const bool useSeparableBlur =
        blurRadius > 0u &&
        (batch.flags & eRenderer2DStyleMediaSingleBlurSample) != 0u &&
        (batch.flags & eRenderer2DStyleTransform2_5D) == 0u;
    if (useSeparableBlur)
    {
        const uint32_t horizontalTop =
            bounds.y > blurRadius ? bounds.y - blurRadius : 0u;
        const uint32_t horizontalBottom = std::min(
            bounds.y + bounds.height + blurRadius,
            swapchain.extent.height);
        const DispatchBounds horizontalBounds {
            bounds.x,
            horizontalTop,
            bounds.width,
            horizontalBottom - horizontalTop
        };
        Renderer2DPushConstants horizontalConstants = make_media_constants(
            horizontalBounds,
            eRenderer2DStyleMediaBlurHorizontal);
        commandBuffer.pushConstants(
            pipelineLayouts[pipelineType],
            vk::ShaderStageFlagBits::eCompute,
            0,
            sizeof(horizontalConstants),
            &horizontalConstants);
        dispatch_bounds(commandBuffer, horizontalBounds);
        insert_compute_memory_barrier(commandBuffer);
    }

    Renderer2DPushConstants constants = make_media_constants(
        bounds,
        useSeparableBlur ? eRenderer2DStyleMediaBlurVertical : 0u);
    commandBuffer.pushConstants(pipelineLayouts[pipelineType],
        vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    dispatch_bounds(commandBuffer, bounds);
    if (synchronize || useSeparableBlur)
    {



        insert_compute_memory_barrier(commandBuffer);
    }
}

void TextPipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const std::vector<Renderer2DBatch>& batches,
    DescriptorScope frameScope,
    DescriptorScope postScope) const
{
    for (const Renderer2DBatch& batch : batches)
    {
        if ((batch.flags & (eRenderer2DStyleShadow | eRenderer2DStyleGlow)) != 0u)
        {
            record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch, frameScope,
                postScope, kTextPassUnderlay);
        }
    }

    for (const Renderer2DBatch& batch : batches)
    {
        record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch, frameScope, postScope,
            kTextPassForeground);
    }
}

void TextPipeline::record_batch(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    const Renderer2DBatch& batch,
    DescriptorScope frameScope,
    DescriptorScope postScope,
    uint32_t textPass,
    bool synchronize) const
{
    const PipelineType pipelineType = PipelineType::eTextMSDF;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);
    bind_post_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, postScope);

    auto record_text_draw = [&](const Renderer2DBatch& drawBatch, uint32_t drawPass, DispatchBoundsMode boundsMode) {
        const DispatchBounds bounds = make_dispatch_bounds(swapchain, drawBatch, boundsMode, false);
        if (bounds.empty())
        {
            return;
        }

        Renderer2DPushConstants constants = make_push_constants(drawBatch, drawPass, bounds.x, bounds.y);



        constants.data.x = pack_dispatch_extent(bounds.width, bounds.height);
        commandBuffer.pushConstants(pipelineLayouts[pipelineType],
            vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
        dispatch_bounds(commandBuffer, bounds);
        if (synchronize)
        {
            insert_compute_memory_barrier(commandBuffer);
        }
    };

    if (textPass == kTextPassUnderlay)
    {
        if ((batch.flags & eRenderer2DStyleShadow) != 0u)
        {
            Renderer2DBatch shadowBatch = batch;
            shadowBatch.color2 = batch.shadowColor;
            shadowBatch.effect0.z = 0.0f;
            shadowBatch.flags &= ~eRenderer2DStyleGlow;
            record_text_draw(shadowBatch, textPass, DispatchBoundsMode::eTextUnderlay);
        }

        if ((batch.flags & eRenderer2DStyleGlow) != 0u)
        {
            Renderer2DBatch glowBatch = batch;
            glowBatch.effect1.x = 0.0f;
            glowBatch.effect1.y = 0.0f;
            glowBatch.effect1.z = 0.0f;
            glowBatch.flags &= ~eRenderer2DStyleShadow;
            record_text_draw(glowBatch, textPass, DispatchBoundsMode::eTextUnderlay);
        }
        return;
    }

    const DispatchBoundsMode boundsMode =
        textPass == kTextPassForeground ? DispatchBoundsMode::eTextForeground :
        DispatchBoundsMode::eText;
    record_text_draw(batch, textPass, boundsMode);
}

void CompositePipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    bool useExternalBackdropUnderlay,
    bool writeNativeSurface,
    bool writeCompositionSurface,
    glm::uvec4 contentRect, Renderer2DViewportFade viewportFade) const
{
    const PipelineType pipelineType = PipelineType::eComposite2D;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts);
    bind_post_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts);
    constexpr uint32_t useExternalBackdropFlag = 1u << 0u;
    constexpr uint32_t writeCompositionSurfaceFlag = 1u << 1u;
    constexpr uint32_t writeNativeSurfaceFlag = 1u << 2u;
    constexpr uint32_t premultiplyNativeSurfaceFlag = 1u << 5u;
    const bool premultiplyNativeSurface = writeNativeSurface &&
        swapchain.compositeAlpha == vk::CompositeAlphaFlagBitsKHR::ePreMultiplied;
    const uint32_t flags =
        (useExternalBackdropUnderlay ? useExternalBackdropFlag : 0u) |
        (writeCompositionSurface ? writeCompositionSurfaceFlag : 0u) |
        (writeNativeSurface ? writeNativeSurfaceFlag : 0u) |
        (premultiplyNativeSurface ? premultiplyNativeSurfaceFlag : 0u);
    DispatchBounds bounds = {};
    if (writeNativeSurface || useExternalBackdropUnderlay)
    {
        bounds = make_full_screen_bounds(swapchain);
    }
    else if (contentRect.z > 0u && contentRect.w > 0u)
    {
        const uint32_t x = std::min(contentRect.x, swapchain.extent.width);
        const uint32_t y = std::min(contentRect.y, swapchain.extent.height);
        bounds = {
            x,
            y,
            std::min(contentRect.z, swapchain.extent.width - x),
            std::min(contentRect.w, swapchain.extent.height - y)
        };
    }
    if (bounds.empty())
    {
        return;
    }

    const Renderer2DCompositeConstants constants { { flags | (viewportFade.enabled ? 16u : 0u), bounds.x, bounds.y, 0u },
        viewportFade.rect, { viewportFade.topHeight, viewportFade.bottomHeight, viewportFade.minimumOpacity, 0.0f } };
    commandBuffer.pushConstants(pipelineLayouts[pipelineType],
        vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    dispatch_bounds(commandBuffer, bounds);
    insert_compute_memory_barrier(commandBuffer);
}

void Hosted3DCompositePipeline::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    DescriptorScope frameScope,
    DescriptorScope postScope,
    glm::uvec4 dispatchRect) const
{
    const PipelineType pipelineType = PipelineType::eCompositeHosted3D;
    if (!bind_pipeline(commandBuffer, pipelineType, pipelines))
    {
        return;
    }

    bind_frame_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, frameScope);
    bind_post_set(commandBuffer, pipelineType, descriptorSets, pipelineLayouts, postScope);
    const DispatchBounds bounds =
        dispatchRect.z > 0u && dispatchRect.w > 0u
        ? DispatchBounds {
            std::min(dispatchRect.x, swapchain.extent.width),
            std::min(dispatchRect.y, swapchain.extent.height),
            std::min(dispatchRect.z, swapchain.extent.width - std::min(dispatchRect.x, swapchain.extent.width)),
            std::min(dispatchRect.w, swapchain.extent.height - std::min(dispatchRect.y, swapchain.extent.height))
        }
        : make_full_screen_bounds(swapchain);
    if (bounds.empty())
    {
        return;
    }

    const glm::uvec4 constants { bounds.x, bounds.y, bounds.width, bounds.height };
    commandBuffer.pushConstants(pipelineLayouts[pipelineType],
        vk::ShaderStageFlagBits::eCompute, 0, sizeof(constants), &constants);
    dispatch_bounds(commandBuffer, bounds);
    insert_compute_memory_barrier(commandBuffer);
}

void Renderer2D::record(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    Renderer2DScene& scene,
    double currentTimeSeconds,
    Renderer3D* renderer3D,
    std::unordered_map<uint32_t, Model3DAsset>* modelAssets,
    std::unordered_map<uint32_t, Media2DAsset>* mediaAssets,
    StorageImage* dynamicRenderTarget,
    StorageImage* staticRenderTarget,
    StorageImage* hosted3DResolveTarget,
    vk::RenderPass hosted3DRenderPass,
    vk::Framebuffer hosted3DFramebuffer,
    bool hosted3DUsesResolveAttachment,
    bool externalBackdropAvailable,
    StorageImage* foregroundBlurRenderTarget,
    Renderer2DTextBatchResources* textBatchResources) const
{
    const auto post_scope = [](DescriptorScope scope) {
        return scope == DescriptorScope::eUICache ? DescriptorScope::eUICachePost : DescriptorScope::ePost;
    };
    const auto record_clear = [&](DescriptorScope scope, glm::uvec4 rect) {
        clear_frame_surface(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, scope, rect);
    };
    const auto record_barrier = [&] { insert_compute_memory_barrier(commandBuffer); };
    const auto record_shape = [&](const Renderer2DBatch& batch, DescriptorScope scope) {
        shapePipeline.record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch, scope, false);
    };
    const auto record_shadow = [&](const Renderer2DBatch& batch, DescriptorScope scope) {
        shadowPipeline.record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch, scope, false);
    };
    const auto record_blur = [&](const Renderer2DBatch& batch, DescriptorScope scope, bool useStatic, bool useExternal) {
        blurPipeline.record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts,
            batch, scope, post_scope(scope), useStatic, useExternal);
    };
    const auto record_foreground = [&](const Renderer2DBatch& batch) {
        blurPipeline.record_foreground_group(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts, batch);
    };
    const auto record_media = [&](const Renderer2DBatch& batch, DescriptorScope scope) {
        mediaPipeline.record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts,
            batch, mediaAssets, scope, post_scope(scope), false);
    };
    const auto record_text = [&](const Renderer2DBatch& batch, DescriptorScope scope, uint32_t pass, bool synchronise) {
        textPipeline.record_batch(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts,
            batch, scope, DescriptorScope::ePost, pass, synchronise);
    };
    const auto batchPipeline = pipelines.find(PipelineType::eTextMSDFBatch);
    const auto batchLayout = pipelineLayouts.find(PipelineType::eTextMSDFBatch);
    const auto record_text_capacity = [&]() -> uint32_t {
        return textBatchResources && textBatchResources->descriptorSet && textBatchResources->glyphConstants &&
            batchPipeline != pipelines.end() && batchPipeline->second &&
            batchLayout != pipelineLayouts.end() && batchLayout->second ? textBatchResources->capacity : 0u;
    };
    if (textBatchResources) textBatchResources->writtenGlyphs = 0u;
    const auto record_text_batch = [&](std::span<const Renderer2DPushConstants> glyphs, uint32_t width, uint32_t height) {
        const uint32_t first = textBatchResources->writtenGlyphs;
        std::memcpy(textBatchResources->glyphConstants + first * sizeof(Renderer2DPushConstants),
            glyphs.data(), glyphs.size_bytes());
        textBatchResources->writtenGlyphs += static_cast<uint32_t>(glyphs.size());
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eCompute, batchPipeline->second);
        bind_frame_set(commandBuffer, PipelineType::eTextMSDFBatch, descriptorSets, pipelineLayouts);
        bind_post_set(commandBuffer, PipelineType::eTextMSDFBatch, descriptorSets, pipelineLayouts);
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eCompute, batchLayout->second,
            2u, 1u, &textBatchResources->descriptorSet, 0u, nullptr);
        const glm::uvec4 constants { first, 0u, 0u, 0u };
        commandBuffer.pushConstants(batchLayout->second, vk::ShaderStageFlagBits::eCompute,
            0u, sizeof(constants), &constants);
        commandBuffer.dispatch(workgroup_count(width), workgroup_count(height), static_cast<uint32_t>(glyphs.size()));
    };
    const auto record_model = [&](const Renderer3DModelBatch& batch, DescriptorScope scope, uint32_t depthLayer) {
        if (!renderer3D || !modelAssets) return;
        const auto found = modelAssets->find(batch.modelId);
        if (found == modelAssets->end()) return;
        auto& asset = found->second;
        const auto* target = scope == DescriptorScope::eUICache ? staticRenderTarget :
            scope == DescriptorScope::eForegroundBlur ? foregroundBlurRenderTarget : dynamicRenderTarget;
        if (!target) return;
        const bool hosted = hosted3DResolveTarget && hosted3DFramebuffer;
        if (!renderer3D->record_model(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts,
            scope, batch, 0u, asset.buffer.triangleCount, depthLayer, &asset.buffer, &asset,
            hosted ? hosted3DResolveTarget : nullptr, hosted3DRenderPass,
            hosted ? hosted3DFramebuffer : vk::Framebuffer {}, hosted3DUsesResolveAttachment) || !hosted) return;
        const auto bounds = make_dispatch_bounds(swapchain, intersect_rect(batch.viewportRect, batch.clipRect), 0.0f);
        if (!bounds.empty())
            hosted3DCompositePipeline.record(commandBuffer, swapchain, pipelines, descriptorSets,
                pipelineLayouts, scope, post_scope(scope), { bounds.x, bounds.y, bounds.width, bounds.height });
    };
    struct
    {
        decltype(record_clear)& clear;
        decltype(record_barrier)& barrier;
        decltype(record_shape)& shape;
        decltype(record_shadow)& shadow;
        decltype(record_blur)& blur;
        decltype(record_foreground)& foreground;
        decltype(record_media)& media;
        decltype(record_text)& text;
        decltype(record_text_capacity)& text_capacity;
        decltype(record_text_batch)& text_batch;
        decltype(record_model)& model;
    } backend { record_clear, record_barrier, record_shape, record_shadow, record_blur, record_foreground,
        record_media, record_text, record_text_capacity, record_text_batch, record_model };
    Renderer2DSceneRecorder::record(backend, swapchain, scene, currentTimeSeconds, externalBackdropAvailable, recording);
}

void Renderer2D::record_composite(
    vk::CommandBuffer commandBuffer,
    Swapchain& swapchain,
    std::unordered_map<PipelineType, vk::Pipeline>& pipelines,
    std::unordered_map<DescriptorScope, vk::DescriptorSet>& descriptorSets,
    std::unordered_map<PipelineType, vk::PipelineLayout>& pipelineLayouts,
    bool useExternalBackdropUnderlay,
    bool writeNativeSurface,
    bool writeCompositionSurface,
    glm::uvec4 contentRect) const
{
    compositePipeline.record(commandBuffer, swapchain, pipelines, descriptorSets, pipelineLayouts,
        useExternalBackdropUnderlay,
        writeNativeSurface,
        writeCompositionSurface,
        contentRect, recording.renderPlanCache.viewportFade);
}

glm::uvec4 Renderer2D::content_bounds() const
{
    return recording.contentBounds;
}

glm::uvec4 Renderer2D::damage_bounds() const
{
    return recording.damageBounds;
}

Renderer2D::RecordDiagnostics Renderer2D::record_diagnostics() const
{
    return recording.recordDiagnostics;
}

void Renderer2D::invalidate_dynamic_surface()
{
    recording.dynamicSurfaceInitialized = false;
    recording.cachedLayerGeneration = 0u;
    recording.cachedLayerReplayBatches.clear();
    recording.currentCachedLayerReplayBatches.clear();
    recording.cachedDynamicEntities.clear();
    recording.presentedBounds.clear();
    recording.currentEntityBounds.clear();
    recording.recordDiagnostics = {};
    recording.renderPlanCache.clear();
    recording.cachedLayerPlanCache.clear();
    recording.dynamicSurfaceBounds = glm::uvec4(0u);
    recording.contentBounds = glm::uvec4(0u);
    recording.damageBounds = glm::uvec4(0u);
}
