// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/common/renderer2d_components.h>

struct Renderer2DRecordingState
{
    struct RecordDiagnostics
    {
        uint32_t cacheRebuilds = 0u;
        uint32_t cachedBatchReplays = 0u;
        uint32_t dynamicBatchReplays = 0u;
        uint32_t textGlyphs = 0u;
        uint32_t textDispatches = 0u;
        uint32_t textBatchDispatches = 0u;
        uint32_t layeredBarriers = 0u;
    };


    mutable Renderer2DRenderPlan renderPlanCache;
    mutable Renderer2DRenderPlan cachedLayerPlanCache;
    mutable RecordDiagnostics recordDiagnostics;
    mutable uint64_t cachedLayerGeneration = 0;
    mutable std::vector<std::pair<uint32_t, std::size_t>> cachedLayerReplayBatches;
    mutable std::vector<std::pair<uint32_t, std::size_t>> currentCachedLayerReplayBatches;
    mutable bool dynamicSurfaceInitialized = false;
    mutable std::vector<uint32_t> cachedDynamicEntities;
    mutable std::vector<std::pair<entt::entity, glm::uvec4>> presentedBounds;
    mutable std::vector<std::pair<entt::entity, glm::uvec4>> currentEntityBounds;
    mutable glm::uvec4 dynamicSurfaceBounds { 0u };
    mutable glm::uvec4 contentBounds { 0u };
    mutable glm::uvec4 damageBounds { 0u };
};
