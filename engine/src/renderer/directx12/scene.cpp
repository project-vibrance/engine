// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "renderer.h"
#include <vibranceUI/factories/mesh_factory.h>
#include "../common/blur_recording.h"
#include "../common/hosted_model.h"
#include "../common/scene_recorder.h"

namespace vibrance::renderer::directx12
{
namespace
{
constexpr auto unordered = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
}

struct Renderer::SceneCommands
{
    Renderer& renderer;
    const decltype(Renderer::extent)& extent;

    ComputeViews views(DescriptorScope scope)
    {
        auto& target = scope == DescriptorScope::eUICache ? renderer.cachedColour :
            scope == DescriptorScope::eForegroundBlur ? renderer.foregroundSource : renderer.dynamicColour;
        ComputeViews result;
        result.colour = &target;
        return result;
    }

    void clear(DescriptorScope scope, glm::uvec4 rect)
    {
        if (scope == DescriptorScope::eForegroundBlur && !renderer.foregroundSource.resource)
            renderer.foregroundSource = renderer.storage();
        if (!rect.z || !rect.w) rect = { 0u, 0u, renderer.extent.width, renderer.extent.height };
        renderer.gpu.dispatch(PipelineType::eClear, views(scope), glm::uvec4(0u, rect.x, rect.y, 0u), rect.z, rect.w);
        barrier();
    }

    void barrier() { renderer.gpu.barrier(); }

    void paint(PipelineType pipeline, const Renderer2DBatch& batch, DescriptorScope scope, DispatchBoundsMode mode)
    {
        const auto bounds = make_dispatch_bounds(*this, batch, mode, false);
        auto constants = make_push_constants(batch, 0u, bounds.x, bounds.y);
        constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, bounds.width, bounds.height);
        renderer.gpu.dispatch(pipeline, views(scope), constants, bounds.width, bounds.height);
    }

    void shape(const Renderer2DBatch& batch, DescriptorScope scope)
    {
        paint(PipelineType::eShape2D, batch, scope, DispatchBoundsMode::eShape);
    }

    void shadow(const Renderer2DBatch& batch, DescriptorScope scope)
    {
        paint(PipelineType::eShadow2D, batch, scope, DispatchBoundsMode::eShadow);
    }

    void blur_dispatch(DescriptorScope scope, Renderer2DPushConstants constants, const DispatchBounds& bounds)
    {
        if (!renderer.temporary.resource) renderer.temporary = renderer.storage();
        if (!renderer.blurSurface.resource) renderer.blurSurface = renderer.storage();
        auto binding = views(scope);
        binding.temporary = &renderer.temporary;
        binding.blur = &renderer.blurSurface;
        binding.cached = &renderer.cachedColour;
        binding.backdrop = &renderer.externalBackdrop;
        constants.data.y = renderer2d_blur_dispatch_flags(constants.data.y, bounds.width, bounds.height);
        renderer.gpu.dispatch(PipelineType::eBlur2D, binding, constants, bounds.width, bounds.height);
        barrier();
    }

    void blur(const Renderer2DBatch& batch, DescriptorScope scope, bool useStatic, bool useExternal)
    {
        record_backdrop_blur(*this, batch, scope == DescriptorScope::eFrame, useStatic, useExternal,
            [&](const auto& constants, const auto& bounds) { blur_dispatch(scope, constants, bounds); });
    }

    void foreground(const Renderer2DBatch& batch)
    {
        record_foreground_blur(*this, batch, [&](const auto& constants, const auto& bounds, bool composite) {
            blur_dispatch(composite ? DescriptorScope::eFrame : DescriptorScope::eForegroundBlur, constants, bounds);
        });
    }

    Texture* font_texture()
    {
        if (!renderer.fontTexture.resource)
        {
            constexpr std::array<unsigned char, 4> empty {};
            renderer.fontTexture = renderer.gpu.upload_texture(1u, 1u, empty, false, false, true);
        }
        return &renderer.fontTexture;
    }

    void text(const Renderer2DBatch& batch, DescriptorScope scope, uint32_t pass, bool synchronise)
    {
        auto binding = views(scope);
        binding.font = font_texture();
        const auto glyph = [&](const Renderer2DBatch& value, DispatchBoundsMode mode) {
            const auto bounds = make_dispatch_bounds(*this, value, mode, false);
            if (bounds.empty()) return;
            auto constants = make_push_constants(value, pass, bounds.x, bounds.y);
            constants.data.x = pack_dispatch_extent(bounds.width, bounds.height);
            renderer.gpu.dispatch(PipelineType::eTextMSDF, binding, constants, bounds.width, bounds.height);
            if (synchronise) barrier();
        };
        if (pass != kTextPassUnderlay)
        {
            glyph(batch, DispatchBoundsMode::eTextForeground);
            return;
        }
        if (batch.flags & eRenderer2DStyleShadow)
        {
            auto shadow = batch;
            shadow.color2 = batch.shadowColor;
            shadow.effect0.z = 0.0f;
            shadow.flags &= ~eRenderer2DStyleGlow;
            glyph(shadow, DispatchBoundsMode::eTextUnderlay);
        }
        if (batch.flags & eRenderer2DStyleGlow)
        {
            auto glow = batch;
            glow.effect1.x = glow.effect1.y = glow.effect1.z = 0.0f;
            glow.flags &= ~eRenderer2DStyleShadow;
            glyph(glow, DispatchBoundsMode::eTextUnderlay);
        }
    }

    uint32_t text_capacity() const { return textCapacity; }

    void text_batch(std::span<const Renderer2DPushConstants> glyphs, uint32_t width, uint32_t height)
    {
        auto binding = views(DescriptorScope::eFrame);
        binding.font = font_texture();
        binding.textBatch = true;
        const glm::uvec4 constants { renderer.gpu.write_glyphs(glyphs), 0u, 0u, 0u };
        renderer.gpu.dispatch(PipelineType::eTextMSDFBatch, binding, constants, width, height,
            static_cast<uint32_t>(glyphs.size()));
    }

    void media(const Renderer2DBatch& batch, DescriptorScope scope)
    {
        const auto asset = renderer.media.find(batch.mediaId);
        if (asset == renderer.media.end() || asset->second.frames.empty()) return;
        const auto bounds = make_dispatch_bounds(*this, batch, DispatchBoundsMode::eExact, false);
        if (bounds.empty()) return;
        auto binding = views(scope);
        auto& frames = asset->second.frames;
        binding.media = &frames[std::min<size_t>(batch.frameIndex, frames.size() - 1u)];
        const auto dispatch = [&](const DispatchBounds& area, uint32_t flags) {
            auto constants = make_push_constants(batch, 0u, area.x, area.y);
            constants.data.y |= flags;
            constants.data.x = renderer2d_primitive_dispatch_data(constants.data.x, area.width, area.height);
            renderer.gpu.dispatch(PipelineType::eMedia2D, binding, constants, area.width, area.height);
        };
        const auto radius = static_cast<uint32_t>(std::clamp(std::lround(batch.effect0.z), 0l, 32l));
        if (radius && (batch.flags & eRenderer2DStyleMediaSingleBlurSample) &&
            !(batch.flags & eRenderer2DStyleTransform2_5D))
        {
            if (!renderer.mediaBlur.resource)
                renderer.mediaBlur = renderer.storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
            binding.mediaBlur = &renderer.mediaBlur;
            const uint32_t top = bounds.y > radius ? bounds.y - radius : 0u;
            const uint32_t bottom = std::min(bounds.y + bounds.height + radius, renderer.extent.height);
            dispatch({ bounds.x, top, bounds.width, bottom - top }, eRenderer2DStyleMediaBlurHorizontal);
            barrier();
            dispatch(bounds, eRenderer2DStyleMediaBlurVertical);
            barrier();
        }
        else dispatch(bounds, 0u);
    }

    void model(const Renderer3DModelBatch& batch, DescriptorScope scope, uint32_t)
    {
        const auto asset = renderer.models.find(batch.modelId);
        if (asset == renderer.models.end()) return;
        const auto bounds = make_dispatch_bounds(*this, intersect_rect(batch.viewportRect, batch.clipRect), 0.0f);
        if (bounds.empty()) return;

        const uint32_t triangles = asset->second.vertices / 3u;
        const uint32_t first = batch.triangleCount ? std::min(batch.firstTriangle, triangles) : 0u;
        const uint32_t end = batch.triangleCount ? first + std::min(batch.triangleCount, triangles - first) : triangles;
        if (first == end) return;

        auto& gpu = renderer.gpu;
        if (!renderer.hosted.resource)
        {
            const auto size = renderer.extent;
            renderer.hosted = gpu.texture(size.width, size.height, colourFormat,
                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, unordered);
            renderer.hostedDepth = gpu.texture(size.width, size.height, depthFormat, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
                D3D12_RESOURCE_STATE_DEPTH_WRITE, gpu.samples);
            if (gpu.samples > 1u)
                renderer.hostedMSAA = gpu.texture(size.width, size.height, colourFormat, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                    D3D12_RESOURCE_STATE_RENDER_TARGET, gpu.samples);
        }
        auto& target = renderer.hostedMSAA.resource ? renderer.hostedMSAA : renderer.hosted;
        const glm::uvec4 rect { bounds.x, bounds.y, bounds.width, bounds.height };
        gpu.begin_model(target, renderer.hostedDepth, batch.viewportRect, rect);
        const auto constants = make_hosted_model_constants(batch, false).graphics;
        const D3D12_VERTEX_BUFFER_VIEW vertices { asset->second.buffer->GetGPUVirtualAddress(),
            asset->second.vertices * static_cast<UINT>(sizeof(Vertex)), sizeof(Vertex) };
        for (const auto& range : asset->second.ranges)
        {
            const uint32_t left = std::max(first * 3u, range.first);
            const uint32_t right = std::min(end * 3u, range.first + range.count);
            if (left < right) gpu.draw_model(vertices, constants, range.textures, range.samplers, left, right - left);
        }
        if (renderer.hostedMSAA.resource)
        {
            gpu.transition(target, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
            gpu.transition(renderer.hosted, D3D12_RESOURCE_STATE_RESOLVE_DEST);
            gpu.commands->ResolveSubresource(renderer.hosted.resource.Get(), 0u, target.resource.Get(), 0u, colourFormat);
        }
        gpu.transition(renderer.hosted, unordered);
        auto binding = views(scope);
        binding.hosted = &renderer.hosted;
        gpu.dispatch(PipelineType::eCompositeHosted3D, binding, rect, bounds.width, bounds.height);
        barrier();
    }
};

void Renderer::render_scene(double now)
{
    SceneCommands commands { *this, extent };
    const bool hasBackdrop = externalBackdrop.resource != nullptr;
    Renderer2DSceneRecorder::record(commands, commands, scene, now, hasBackdrop, recording);
    ComputeViews binding;
    binding.colour = &dynamicColour;
    binding.cached = &cachedColour;
    binding.backdrop = &externalBackdrop;
    binding.temporary = &output;
    const auto& fade = recording.renderPlanCache.viewportFade;
    const auto flags = 4u | (hasBackdrop && !transparent && !composition.available() ? 1u : 0u) | (fade.enabled ? 16u : 0u) |
        (transparent || composition.available() ? 32u : 0u);
    const Renderer2DCompositeConstants constants { { flags, 0u, 0u, 0u }, fade.rect,
        { fade.topHeight, fade.bottomHeight, fade.minimumOpacity, 0.0f } };
    gpu.dispatch(PipelineType::eComposite2D, binding, constants, extent.width, extent.height);
    gpu.barrier();
}
}
