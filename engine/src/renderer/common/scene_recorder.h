// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "scene_helpers.h"
#include "entity_bounds.h"
#include "render_op_order.h"
#include "text_batch.h"
#include <vibranceUI/renderer/common/detail/scene_recording_state.h>
#include <array>

class Renderer2DSceneRecorder
{
public:
    template<class Backend>
    static void record(Backend& backend, const auto& surface, Renderer2DScene& scene,
        double currentTimeSeconds, bool externalBackdropAvailable, const Renderer2DRecordingState& state)
    {
        auto& renderPlanCache = state.renderPlanCache;
        auto& cachedLayerPlanCache = state.cachedLayerPlanCache;
        auto& recordDiagnostics = state.recordDiagnostics;
        auto& cachedLayerGeneration = state.cachedLayerGeneration;
        auto& cachedLayerReplayBatches = state.cachedLayerReplayBatches;
        auto& currentCachedLayerReplayBatches = state.currentCachedLayerReplayBatches;
        auto& dynamicSurfaceInitialized = state.dynamicSurfaceInitialized;
        auto& cachedDynamicEntities = state.cachedDynamicEntities;
        auto& presentedBounds = state.presentedBounds;
        auto& currentEntityBounds = state.currentEntityBounds;
        auto& dynamicSurfaceBounds = state.dynamicSurfaceBounds;
        auto& contentBounds = state.contentBounds;
        auto& damageBounds = state.damageBounds;

        const auto previousViewportFade = renderPlanCache.viewportFade;
        scene.build_render_plan(renderPlanCache, currentTimeSeconds, cachedLayerGeneration);
        recordDiagnostics = {};

        if (renderPlanCache.dynamicEntities != cachedDynamicEntities &&
            !renderPlanCache.rebuildCachedLayer)
        {

            scene.build_render_plan(renderPlanCache, currentTimeSeconds, 0u);
        }
        cachedDynamicEntities.assign(
            renderPlanCache.dynamicEntities.begin(), renderPlanCache.dynamicEntities.end());

        if (!dynamicSurfaceInitialized ||
            (dynamicSurfaceBounds.z > 0u && dynamicSurfaceBounds.w > 0u))
        {
            backend.clear(DescriptorScope::eFrame,
                dynamicSurfaceInitialized ? dynamicSurfaceBounds : glm::uvec4(0u));
        }
        dynamicSurfaceInitialized = true;

        DispatchBounds currentDynamicSurfaceBounds = {};
        const auto include_dynamic_surface_bounds = [&](const DispatchBounds& bounds) {
            if (bounds.empty())
            {
                return;
            }
            if (currentDynamicSurfaceBounds.empty())
            {
                currentDynamicSurfaceBounds = bounds;
                return;
            }
            const uint32_t left = std::min(currentDynamicSurfaceBounds.x, bounds.x);
            const uint32_t top = std::min(currentDynamicSurfaceBounds.y, bounds.y);
            const uint32_t right = std::max(
                currentDynamicSurfaceBounds.x + currentDynamicSurfaceBounds.width,
                bounds.x + bounds.width);
            const uint32_t bottom = std::max(
                currentDynamicSurfaceBounds.y + currentDynamicSurfaceBounds.height,
                bounds.y + bounds.height);
            currentDynamicSurfaceBounds = {
                left,
                top,
                right - left,
                bottom - top
            };
        };

        auto record_layered_ops = [&](
            const std::vector<Renderer2DBatch>& panelBlurs,
            const std::vector<Renderer2DBatch>& shadows,
            const std::vector<Renderer2DBatch>& blurs,
            const std::vector<Renderer2DBatch>& shapes,
            const std::vector<Renderer2DBatch>& media,
            const std::vector<Renderer2DBatch>& texts,
            const std::vector<Renderer3DModelBatch>& models,
            DescriptorScope frameScope,
            bool includeStaticBackdrop,
            bool includeExternalBackdrop) {
            std::vector<Renderer2DRenderOp> ops;
            ops.reserve(panelBlurs.size() + shadows.size() + blurs.size() + shapes.size() + media.size() +
                texts.size() * 2u + models.size());
            add_render_ops(ops, panelBlurs, Renderer2DRenderOpType::ePanelBlur);
            add_render_ops(ops, shadows, Renderer2DRenderOpType::eShadow);
            add_render_ops(ops, blurs, Renderer2DRenderOpType::eBlur);
            add_render_ops(ops, shapes, Renderer2DRenderOpType::eShape);
            add_render_ops(ops, media, Renderer2DRenderOpType::eMedia);
            add_model_ops(ops, models);
            for (const Renderer2DBatch& batch : texts)
            {
                if ((batch.flags & (eRenderer2DStyleShadow | eRenderer2DStyleGlow)) != 0u)
                {
                    ops.push_back({
                        Renderer2DRenderOpType::eTextUnderlay,
                        &batch,
                        nullptr,
                        batch.entity,
                        batch.stackLayer,
                        batch.stackOrder,
                        batch.layer,
                        batch.order,
                        batch.alwaysOnTop
                    });
                }
                ops.push_back({
                    Renderer2DRenderOpType::eText,
                    &batch,
                    nullptr,
                    batch.entity,
                    batch.stackLayer,
                    batch.stackOrder,
                    batch.layer,
                    batch.order,
                    batch.alwaysOnTop
                });
            }
            sort_render_ops(ops);

            std::vector<DispatchBounds> pendingWrites;
            pendingWrites.reserve(ops.size());

            const auto flush_pending_writes = [&]() {
                if (pendingWrites.empty())
                {
                    return;
                }
                backend.barrier();
                ++recordDiagnostics.layeredBarriers;
                pendingWrites.clear();
            };

            const auto prepare_simple_write = [&](const DispatchBounds& bounds) {
                if (bounds.empty())
                {
                    return false;
                }

                const bool overlapsPendingWrite =
                    frameScope == DescriptorScope::eUICache ||
                    std::any_of(
                        pendingWrites.begin(),
                        pendingWrites.end(),
                        [&](const DispatchBounds& pending) {
                            return dispatch_bounds_overlap(pending, bounds);
                        });
                if (overlapsPendingWrite)
                {
                    flush_pending_writes();
                }
                pendingWrites.push_back(bounds);
                return true;
            };

            std::vector<DispatchBounds> textBounds;
            std::vector<DispatchBounds> textWriteBounds;
            std::vector<const Renderer2DBatch*> textBatches;
            vibrance::renderer::TextBatchPlan textBatchPlan;
            const bool canBatchText = frameScope == DescriptorScope::eFrame && backend.text_capacity() >= 2u;
            uint32_t glyphsWritten = 0u;

            if (canBatchText && glyphsWritten < backend.text_capacity() &&
                backend.text_capacity() - glyphsWritten >= 2u)
            {

                const auto simple_mode = [](const Renderer2DRenderOp& op) -> std::optional<DispatchBoundsMode> {
                    DispatchBoundsMode mode;
                    switch (op.type)
                    {
                    case Renderer2DRenderOpType::eShape: mode = DispatchBoundsMode::eShape; break;
                    case Renderer2DRenderOpType::eShadow: mode = DispatchBoundsMode::eShadow; break;
                    case Renderer2DRenderOpType::eMedia:

                        if (op.batch && op.batch->effect0.z >= 0.5f) return std::nullopt;
                        mode = DispatchBoundsMode::eExact;
                        break;
                    case Renderer2DRenderOpType::eText: mode = DispatchBoundsMode::eTextForeground; break;
                    default: return std::nullopt;
                    }
                    return mode;
                };
                std::vector<Renderer2DRenderOp> orderedOps;
                std::vector<DispatchBounds> simpleBounds;
                std::vector<uint8_t> foregroundText;
                vibrance::renderer::SimpleRenderOrder simpleOrder;
                orderedOps.reserve(ops.size());
                for (std::size_t first = 0u; first < ops.size();)
                {
                    simpleBounds.clear();
                    foregroundText.clear();
                    uint32_t foregroundCount = 0u;
                    std::size_t end = first;
                    for (; end < ops.size() && end - first < vibrance::renderer::kTextBatchPlanningGlyphLimit; ++end)
                    {
                        if (!simple_mode(ops[end])) break;
                        foregroundText.push_back(ops[end].type == Renderer2DRenderOpType::eText ? 1u : 0u);
                        foregroundCount += foregroundText.back();
                    }
                    if (end == first)
                    {
                        orderedOps.push_back(ops[first++]);
                        continue;
                    }

                    if (foregroundCount < 2u || foregroundCount == end - first)
                    {
                        orderedOps.insert(orderedOps.end(), ops.begin() + first, ops.begin() + end);
                        first = end;
                        continue;
                    }

                    for (std::size_t index = first; index < end; ++index)
                    {
                        const auto& op = ops[index];
                        simpleBounds.push_back(op.batch ? make_dispatch_bounds(surface, *op.batch,
                            *simple_mode(op), op.type != Renderer2DRenderOpType::eText) : DispatchBounds {});
                    }
                    vibrance::renderer::build_simple_render_order(
                        std::span<const DispatchBounds>(simpleBounds),
                        std::span<const uint8_t>(foregroundText), simpleOrder);
                    for (const uint32_t index : simpleOrder.indices)
                        orderedOps.push_back(ops[first + index]);
                    first = end;
                }
                ops.swap(orderedOps);
            }

            uint32_t modelOrdinal = 0;
            for (std::size_t opIndex = 0u; opIndex < ops.size(); ++opIndex)
            {
                const Renderer2DRenderOp& op = ops[opIndex];
                if (canBatchText && op.type == Renderer2DRenderOpType::eText &&
                    glyphsWritten < backend.text_capacity() &&
                    backend.text_capacity() - glyphsWritten >= 2u)
                {
                    textBounds.clear();
                    textWriteBounds.clear();
                    textBatches.clear();
                    std::size_t runEnd = opIndex;
                    for (; runEnd < ops.size() &&
                        runEnd - opIndex < vibrance::renderer::kTextBatchPlanningGlyphLimit &&
                        ops[runEnd].type == Renderer2DRenderOpType::eText; ++runEnd)
                    {
                        if (ops[runEnd].batch == nullptr)
                        {
                            continue;
                        }
                        const auto& batch = *ops[runEnd].batch;
                        textBounds.push_back(make_dispatch_bounds(
                            surface, batch, DispatchBoundsMode::eTextForeground, false));
                        textWriteBounds.push_back(make_dispatch_bounds(
                            surface, batch, DispatchBoundsMode::eTextForeground));
                        textBatches.push_back(&batch);
                    }
                    vibrance::renderer::build_text_batch_plan(
                        std::span<const DispatchBounds>(textBounds), textBatchPlan,
                        std::span<const DispatchBounds>(pendingWrites));
                    for (const auto& group : textBatchPlan.groups)
                    {
                        recordDiagnostics.textGlyphs += group.count;
                        const bool hasCapacity =
                            glyphsWritten <= backend.text_capacity() &&
                            group.count <= backend.text_capacity() - glyphsWritten;
                        if (group.count == 1u || !hasCapacity)
                        {
                            for (uint32_t offset = 0u; offset < group.count; ++offset)
                            {
                                const uint32_t index = textBatchPlan.glyphIndices[group.first + offset];
                                if (prepare_simple_write(textBounds[index]))
                                {
                                    include_dynamic_surface_bounds(textWriteBounds[index]);
                                    backend.text(*textBatches[index], frameScope, kTextPassForeground, false);
                                    ++recordDiagnostics.textDispatches;
                                }
                            }
                            continue;
                        }

                        const bool overlapsPendingWrite = std::any_of(
                            textBatchPlan.glyphIndices.begin() + group.first,
                            textBatchPlan.glyphIndices.begin() + group.first + group.count,
                            [&](uint32_t index) {
                                return std::any_of(pendingWrites.begin(), pendingWrites.end(),
                                    [&](const DispatchBounds& pending) {
                                        return dispatch_bounds_overlap(pending, textBounds[index]);
                                    });
                            });
                        if (overlapsPendingWrite)
                        {
                            flush_pending_writes();
                        }
                        std::array<Renderer2DPushConstants, vibrance::renderer::kTextBatchGlyphLimit> glyphs;
                        for (uint32_t offset = 0u; offset < group.count; ++offset)
                        {
                            const uint32_t index = textBatchPlan.glyphIndices[group.first + offset];
                            const auto& bounds = textBounds[index];
                            Renderer2DPushConstants constants = make_push_constants(
                                *textBatches[index], kTextPassForeground, bounds.x, bounds.y);
                            constants.data.x = pack_dispatch_extent(bounds.width, bounds.height);
                            glyphs[offset] = constants;
                            pendingWrites.push_back(textBounds[index]);
                            include_dynamic_surface_bounds(textWriteBounds[index]);
                        }
                        glyphsWritten += group.count;
                        backend.text_batch(std::span(glyphs).first(group.count), group.width, group.height);
                        ++recordDiagnostics.textDispatches;
                        ++recordDiagnostics.textBatchDispatches;
                    }
                    opIndex = runEnd - 1u;
                    continue;
                }
                if (op.type == Renderer2DRenderOpType::eModel3D)
                {
                    flush_pending_writes();
                    if (op.model)
                    {
                        if (frameScope == DescriptorScope::eFrame)
                        {
                            include_dynamic_surface_bounds(make_dispatch_bounds(
                                surface, intersect_rect(op.model->viewportRect, op.model->clipRect), 2.0f));
                        }
                        const uint32_t depthLayer = kHostedModelDepthMax - std::min(modelOrdinal++, kHostedModelDepthMax);
                        backend.model(*op.model, frameScope, depthLayer);
                    }
                    continue;
                }

                if (op.batch == nullptr)
                {
                    continue;
                }

                switch (op.type)
                {
                case Renderer2DRenderOpType::ePanelBlur:
                    flush_pending_writes();
                    if (frameScope == DescriptorScope::eFrame)
                    {
                        include_dynamic_surface_bounds(
                            make_blur_dispatch_bounds(surface, *op.batch));
                    }
                    backend.blur(*op.batch, frameScope, includeStaticBackdrop, includeExternalBackdrop);
                    break;
                case Renderer2DRenderOpType::eShadow:
                {
                    const DispatchBounds bounds = make_dispatch_bounds(
                        surface, *op.batch, DispatchBoundsMode::eShadow);
                    if (prepare_simple_write(bounds))
                    {
                        if (frameScope == DescriptorScope::eFrame)
                        {
                            include_dynamic_surface_bounds(bounds);
                        }
                        backend.shadow(*op.batch, frameScope);
                    }
                    break;
                }
                case Renderer2DRenderOpType::eBlur:
                    flush_pending_writes();
                    if (frameScope == DescriptorScope::eFrame)
                    {
                        include_dynamic_surface_bounds(
                            make_blur_dispatch_bounds(surface, *op.batch));
                    }
                    backend.blur(*op.batch, frameScope, includeStaticBackdrop, includeExternalBackdrop);
                    break;
                case Renderer2DRenderOpType::eShape:
                {
                    const DispatchBounds bounds = make_dispatch_bounds(
                        surface, *op.batch, DispatchBoundsMode::eShape);
                    if (prepare_simple_write(bounds))
                    {
                        if (frameScope == DescriptorScope::eFrame)
                        {
                            include_dynamic_surface_bounds(bounds);
                        }
                        backend.shape(*op.batch, frameScope);
                    }
                    break;
                }
                case Renderer2DRenderOpType::eMedia:
                {
                    const DispatchBounds bounds = make_dispatch_bounds(
                        surface, *op.batch, DispatchBoundsMode::eExact);
                    if (prepare_simple_write(bounds))
                    {
                        if (frameScope == DescriptorScope::eFrame)
                        {
                            include_dynamic_surface_bounds(bounds);
                        }
                        backend.media(*op.batch, frameScope);
                    }
                    break;
                }
                case Renderer2DRenderOpType::eModel3D:
                    break;
                case Renderer2DRenderOpType::eTextUnderlay:
                    flush_pending_writes();
                    if (frameScope == DescriptorScope::eFrame)
                    {
                        include_dynamic_surface_bounds(make_dispatch_bounds(
                            surface, *op.batch, DispatchBoundsMode::eTextUnderlay));
                    }
                    backend.text(*op.batch, frameScope, kTextPassUnderlay, true);
                    break;
                case Renderer2DRenderOpType::eText:
                {
                    const DispatchBounds bounds = make_dispatch_bounds(
                        surface, *op.batch, DispatchBoundsMode::eTextForeground, false);
                    if (prepare_simple_write(bounds))
                    {
                        if (frameScope == DescriptorScope::eFrame)
                        {
                            include_dynamic_surface_bounds(make_dispatch_bounds(
                                surface, *op.batch, DispatchBoundsMode::eTextForeground));
                        }
                        backend.text(*op.batch, frameScope, kTextPassForeground, false);
                        ++recordDiagnostics.textGlyphs;
                        ++recordDiagnostics.textDispatches;
                    }
                    break;
                }
                }
            }
            flush_pending_writes();
        };

        entt::entity foregroundBlurRoot = entt::null;
        float foregroundBlurRadius = 0.0f;
        const auto foregroundBlurGroups =
            scene.registry().view<const ForegroundBlurGroup2DComponent>();
        for (const entt::entity entity : foregroundBlurGroups)
        {
            const float radius =
                foregroundBlurGroups.get<const ForegroundBlurGroup2DComponent>(entity).radius;
            if (radius > 0.01f || scene.registry().all_of<ForegroundViewportFade2DComponent>(entity))
            {
                foregroundBlurRoot = entity;
                foregroundBlurRadius = radius;
                break;
            }
        }

        auto split_foreground_group = [&](const std::vector<Renderer2DBatch>& source,
                                          std::vector<Renderer2DBatch>& regular,
                                          std::vector<Renderer2DBatch>& grouped) {
            regular.clear();
            grouped.clear();
            for (const Renderer2DBatch& batch : source)
            {
                (foregroundBlurRoot != entt::null &&
                    batch.foregroundBlurGroup == foregroundBlurRoot ? grouped : regular)
                    .push_back(batch);
            }
        };
        Renderer2DRenderPlan regularForegroundPlan {};
        Renderer2DRenderPlan groupedForegroundPlan {};
        if (foregroundBlurRoot != entt::null)
        {
            split_foreground_group(renderPlanCache.panelBlurs, regularForegroundPlan.panelBlurs, groupedForegroundPlan.panelBlurs);
            split_foreground_group(renderPlanCache.shadows, regularForegroundPlan.shadows, groupedForegroundPlan.shadows);
            split_foreground_group(renderPlanCache.blurs, regularForegroundPlan.blurs, groupedForegroundPlan.blurs);
            split_foreground_group(renderPlanCache.shapes, regularForegroundPlan.shapes, groupedForegroundPlan.shapes);
            split_foreground_group(renderPlanCache.media, regularForegroundPlan.media, groupedForegroundPlan.media);
            split_foreground_group(renderPlanCache.texts, regularForegroundPlan.texts, groupedForegroundPlan.texts);
            regularForegroundPlan.models.reserve(renderPlanCache.models.size());
            groupedForegroundPlan.models.reserve(renderPlanCache.models.size());
            for (const Renderer3DModelBatch& model : renderPlanCache.models)
            {
                (model.foregroundBlurGroup == foregroundBlurRoot ?
                    groupedForegroundPlan.models : regularForegroundPlan.models).push_back(model);
            }
        }

        const Renderer2DRenderPlan& regularPlan = foregroundBlurRoot == entt::null ?
            renderPlanCache : regularForegroundPlan;

        Renderer2DBatch foregroundBlurBatch {};
        DispatchBounds foregroundBlurContentBounds {};
        if (foregroundBlurRoot != entt::null)
        {
            foregroundBlurContentBounds =
                make_dynamic_coverage_bounds(surface, groupedForegroundPlan);
            if (!foregroundBlurContentBounds.empty())
            {
                foregroundBlurBatch.entity = foregroundBlurRoot;
                foregroundBlurBatch.primitive = Renderer2DPrimitive::eRectangle;
                foregroundBlurBatch.rect = {
                    static_cast<float>(foregroundBlurContentBounds.x),
                    static_cast<float>(foregroundBlurContentBounds.y),
                    static_cast<float>(foregroundBlurContentBounds.width),
                    static_cast<float>(foregroundBlurContentBounds.height)
                };
                foregroundBlurBatch.clipRect = {
                    0.0f, 0.0f,
                    static_cast<float>(surface.extent.width),
                    static_cast<float>(surface.extent.height)
                };
                foregroundBlurBatch.effect0 = {
                    foregroundBlurRadius, 1.0f, 0.0f, 1.0f
                };
                foregroundBlurBatch.color2 = foreground_viewport_fade(scene.registry(), foregroundBlurRoot, currentTimeSeconds);
                const DispatchBounds sourceClearBounds = make_dispatch_bounds(
                    surface,
                    expand_and_clip_rect(
                        foregroundBlurBatch.rect,
                        foregroundBlurRadius * 2.0f + 2.0f,
                        foregroundBlurBatch.clipRect),
                    0.0f);
                backend.clear(DescriptorScope::eForegroundBlur,
                    { sourceClearBounds.x, sourceClearBounds.y,
                        sourceClearBounds.width, sourceClearBounds.height });
                record_layered_ops(
                    groupedForegroundPlan.panelBlurs, groupedForegroundPlan.shadows,
                    groupedForegroundPlan.blurs, groupedForegroundPlan.shapes,
                    groupedForegroundPlan.media, groupedForegroundPlan.texts,
                    groupedForegroundPlan.models,
                    DescriptorScope::eForegroundBlur,
                false, false);
            }
        }

        auto include_dynamic_layer = [](
            const RenderLayer2DKey& layer,
            bool& hasLayer,
            RenderLayer2DKey& lowestLayer) {
            if (!hasLayer || render_layer_key_less(layer, lowestLayer))
            {
                lowestLayer = layer;
                hasLayer = true;
            }
        };

        bool hasDynamicLayer = false;
        RenderLayer2DKey lowestDynamicLayer {};
        auto include_dynamic_batches = [&](const std::vector<Renderer2DBatch>& batches) {
            for (const Renderer2DBatch& batch : batches)
            {
                include_dynamic_layer(render_layer_key(batch), hasDynamicLayer, lowestDynamicLayer);
            }
        };
        include_dynamic_batches(renderPlanCache.panelBlurs);
        include_dynamic_batches(renderPlanCache.shadows);
        include_dynamic_batches(renderPlanCache.blurs);
        include_dynamic_batches(renderPlanCache.shapes);
        include_dynamic_batches(renderPlanCache.media);
        include_dynamic_batches(renderPlanCache.texts);
        for (const Renderer3DModelBatch& model : renderPlanCache.models)
        {
            include_dynamic_layer(render_layer_key(model), hasDynamicLayer, lowestDynamicLayer);
        }

        DispatchBounds dynamicCoverageBounds =
            make_dynamic_coverage_bounds(surface, renderPlanCache);
        if (hasDynamicLayer)
        {
            const Renderer2DRenderPlan& staticPlan = renderPlanCache.rebuildCachedLayer ?
                renderPlanCache : cachedLayerPlanCache;
            dynamicCoverageBounds = expand_cached_replay_bounds(
                surface, staticPlan, lowestDynamicLayer, dynamicCoverageBounds);
        }

        auto append_cached_overlays = [&](
            std::vector<Renderer2DBatch>& target,
            const std::vector<Renderer2DBatch>& cached,
            Renderer2DRenderOpType type) {
            for (const auto& selected : cachedLayerReplayBatches)
            {
                if (selected.first == static_cast<uint32_t>(type))
                {
                    target.push_back(cached[selected.second]);
                }
            }
        };

        auto store_cached_layer_plan = [&]() {
            cachedLayerPlanCache.cachedPanelBlurs = renderPlanCache.cachedPanelBlurs;
            cachedLayerPlanCache.cachedShadows = renderPlanCache.cachedShadows;
            cachedLayerPlanCache.cachedBlurs = renderPlanCache.cachedBlurs;
            cachedLayerPlanCache.cachedShapes = renderPlanCache.cachedShapes;
            cachedLayerPlanCache.cachedMedia = renderPlanCache.cachedMedia;
            cachedLayerPlanCache.cachedTexts = renderPlanCache.cachedTexts;
        };

        const Renderer2DRenderPlan& currentStaticPlan = renderPlanCache.rebuildCachedLayer ?
            renderPlanCache : cachedLayerPlanCache;
        collect_cached_replay_membership(surface, currentStaticPlan, lowestDynamicLayer,
            dynamicCoverageBounds, hasDynamicLayer, currentCachedLayerReplayBatches);

        const bool rebuildForDynamicCutoff =
            currentCachedLayerReplayBatches != cachedLayerReplayBatches;
        const bool rebuildCachedLayer = renderPlanCache.rebuildCachedLayer || rebuildForDynamicCutoff;
        recordDiagnostics.cacheRebuilds = rebuildCachedLayer ? 1u : 0u;
        recordDiagnostics.cachedBatchReplays =
            static_cast<uint32_t>(currentCachedLayerReplayBatches.size());
        recordDiagnostics.dynamicBatchReplays = static_cast<uint32_t>(
            renderPlanCache.panelBlurs.size() + renderPlanCache.shadows.size() +
            renderPlanCache.blurs.size() + renderPlanCache.shapes.size() +
            renderPlanCache.media.size() + renderPlanCache.texts.size() +
            renderPlanCache.models.size());

        if (rebuildCachedLayer)
        {

            const Renderer2DRenderPlan& staticPlan = renderPlanCache.rebuildCachedLayer ?
                renderPlanCache :
                cachedLayerPlanCache;
            std::vector<Renderer2DBatch> cachedPanelBlurs = staticPlan.cachedPanelBlurs;
            std::vector<Renderer2DBatch> cachedShadows = staticPlan.cachedShadows;
            std::vector<Renderer2DBatch> cachedBlurs = staticPlan.cachedBlurs;
            std::vector<Renderer2DBatch> cachedShapes = staticPlan.cachedShapes;
            std::vector<Renderer2DBatch> cachedMedia = staticPlan.cachedMedia;
            std::vector<Renderer2DBatch> cachedTexts = staticPlan.cachedTexts;

            if (hasDynamicLayer)
            {

                auto remove_replayed_overlays = [&] (
                    std::vector<Renderer2DBatch>& batches,
                    Renderer2DRenderOpType type) {
                    std::size_t index = 0u;
                    batches.erase(
                        std::remove_if(
                            batches.begin(),
                            batches.end(),
                            [&](const Renderer2DBatch&) {
                                return std::binary_search(currentCachedLayerReplayBatches.begin(),
                                    currentCachedLayerReplayBatches.end(),
                                    std::pair<uint32_t, std::size_t> {
                                        static_cast<uint32_t>(type), index++ });
                            }),
                        batches.end());
                };
                remove_replayed_overlays(cachedPanelBlurs, Renderer2DRenderOpType::ePanelBlur);
                remove_replayed_overlays(cachedShadows, Renderer2DRenderOpType::eShadow);
                remove_replayed_overlays(cachedBlurs, Renderer2DRenderOpType::eBlur);
                remove_replayed_overlays(cachedShapes, Renderer2DRenderOpType::eShape);
                remove_replayed_overlays(cachedMedia, Renderer2DRenderOpType::eMedia);
                remove_replayed_overlays(cachedTexts, Renderer2DRenderOpType::eText);
            }

            backend.clear(DescriptorScope::eUICache, {});
            record_layered_ops(
                cachedPanelBlurs,
                cachedShadows,
                cachedBlurs,
                cachedShapes,
                cachedMedia,
                cachedTexts,
                {},
                DescriptorScope::eUICache,
                false,
                externalBackdropAvailable);
            if (renderPlanCache.rebuildCachedLayer)
            {
                store_cached_layer_plan();
                cachedLayerGeneration = scene.cache_generation();
            }
            cachedLayerReplayBatches.swap(currentCachedLayerReplayBatches);
        }

        if (hasDynamicLayer)
        {

            std::vector<Renderer2DBatch> panelBlurs = regularPlan.panelBlurs;
            std::vector<Renderer2DBatch> shadows = regularPlan.shadows;
            std::vector<Renderer2DBatch> blurs = regularPlan.blurs;
            std::vector<Renderer2DBatch> shapes = regularPlan.shapes;
            std::vector<Renderer2DBatch> media = regularPlan.media;
            std::vector<Renderer2DBatch> texts = regularPlan.texts;

            append_cached_overlays(
                panelBlurs,
                cachedLayerPlanCache.cachedPanelBlurs,
                Renderer2DRenderOpType::ePanelBlur);
            append_cached_overlays(
                shadows,
                cachedLayerPlanCache.cachedShadows,
                Renderer2DRenderOpType::eShadow);
            append_cached_overlays(
                blurs,
                cachedLayerPlanCache.cachedBlurs,
                Renderer2DRenderOpType::eBlur);
            append_cached_overlays(
                shapes,
                cachedLayerPlanCache.cachedShapes,
                Renderer2DRenderOpType::eShape);
            append_cached_overlays(
                media,
                cachedLayerPlanCache.cachedMedia,
                Renderer2DRenderOpType::eMedia);
            append_cached_overlays(
                texts,
                cachedLayerPlanCache.cachedTexts,
                Renderer2DRenderOpType::eText);

            record_layered_ops(
                panelBlurs,
                shadows,
                blurs,
                shapes,
                media,
                texts,
                regularPlan.models,
                DescriptorScope::eFrame,
                true,
                externalBackdropAvailable);
        }
        else
        {
            record_layered_ops(
                regularPlan.panelBlurs,
                regularPlan.shadows,
                regularPlan.blurs,
                regularPlan.shapes,
                regularPlan.media,
                regularPlan.texts,
                regularPlan.models,
                DescriptorScope::eFrame,
                true,
                externalBackdropAvailable);
        }

        if (!foregroundBlurContentBounds.empty())
        {
            const DispatchBounds blurBounds =
                make_blur_dispatch_bounds(surface, foregroundBlurBatch);
            include_dynamic_surface_bounds(blurBounds);
            backend.foreground(foregroundBlurBatch);
        }

        const DispatchBounds visibleBounds = collect_rendered_bounds(
            surface, renderPlanCache, cachedLayerPlanCache,
            foregroundBlurContentBounds.empty() ? nullptr : &foregroundBlurBatch,
            currentEntityBounds);
        auto include_bounds = [&](DispatchBounds& target, const DispatchBounds& bounds) {
            if (bounds.empty())
            {
                return;
            }
            if (target.empty())
            {
                target = bounds;
                return;
            }
            const uint32_t left = std::min(target.x, bounds.x);
            const uint32_t top = std::min(target.y, bounds.y);
            const uint32_t right = std::max(
                target.x + target.width,
                bounds.x + bounds.width);
            const uint32_t bottom = std::max(
                target.y + target.height,
                bounds.y + bounds.height);
            target = { left, top, right - left, bottom - top };
        };
        contentBounds = {
            visibleBounds.x,
            visibleBounds.y,
            visibleBounds.width,
            visibleBounds.height
        };
        vibrance::renderer::coalesce_entity_bounds(currentEntityBounds);

        DispatchBounds trackedDamage = {};

        if (rebuildCachedLayer || scene.fullDamagePending_ || previousViewportFade != renderPlanCache.viewportFade)
        {
            trackedDamage = make_full_screen_bounds(surface);
        }
        else
        {
            const auto include_entity_rect = [&](const auto& bounds) {
                include_bounds(
                    trackedDamage,
                    DispatchBounds {
                        bounds.second.x,
                        bounds.second.y,
                        bounds.second.z,
                        bounds.second.w });
            };

            vibrance::renderer::collect_entity_damage(
                currentEntityBounds, presentedBounds, include_entity_rect,
                [&](entt::entity entity) {
                    return scene.damage_pending(entity, currentTimeSeconds);
                });

            std::vector<vibrance::renderer::BackdropDependency> backdropDependencies;
            const auto include_dependency = [&](const Renderer2DBatch& batch) {
                const auto reads = make_blur_source_dispatch_bounds(surface, batch);
                const auto writes = (batch.flags & eRenderer2DStyleLiquidGlass) != 0u ?
                    make_liquid_output_dispatch_bounds(surface, batch) : make_blur_dispatch_bounds(surface, batch);
                backdropDependencies.push_back({
                    { reads.x, reads.y, reads.width, reads.height },
                    { writes.x, writes.y, writes.width, writes.height } });
            };
            const auto include_dependencies = [&](const std::vector<Renderer2DBatch>& batches) {
                for (const Renderer2DBatch& batch : batches) include_dependency(batch);
            };
            include_dependencies(renderPlanCache.panelBlurs);
            include_dependencies(renderPlanCache.blurs);
            include_dependencies(cachedLayerPlanCache.cachedPanelBlurs);
            include_dependencies(cachedLayerPlanCache.cachedBlurs);
            if (!foregroundBlurContentBounds.empty()) include_dependency(foregroundBlurBatch);
            const auto dependentDamage = vibrance::renderer::include_backdrop_damage(
                { trackedDamage.x, trackedDamage.y, trackedDamage.width, trackedDamage.height },
                backdropDependencies);
            trackedDamage = { dependentDamage.x, dependentDamage.y, dependentDamage.z, dependentDamage.w };
        }

        const DispatchBounds alignedDamage = align_dispatch_bounds_to_workgroups(
            surface,
            trackedDamage);
        damageBounds = {
            alignedDamage.x,
            alignedDamage.y,
            alignedDamage.width,
            alignedDamage.height };
        const DispatchBounds alignedDynamicSurface =
            align_dispatch_bounds_to_workgroups(surface, currentDynamicSurfaceBounds);
        dynamicSurfaceBounds = {
            alignedDynamicSurface.x,
            alignedDynamicSurface.y,
            alignedDynamicSurface.width,
            alignedDynamicSurface.height };
        presentedBounds.swap(currentEntityBounds);

        scene.commit_presented_bounds({});
    }
};
