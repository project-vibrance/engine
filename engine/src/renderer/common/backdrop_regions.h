// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/common/renderer2d_components.h>
#include <vibranceUI/graphics/backdrop.h>
#include <vibranceUI/ui/layout_direction.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vibrance::renderer
{
inline bool same_backdrop_region(
        const SystemBackdropRegion& left,
        const SystemBackdropRegion& right)
    {
        const auto close = [](float a, float b) {
            return a == b ||
                (std::isfinite(a) && std::isfinite(b) &&
                    std::abs(a - b) <= 0.05f);
        };
        return left.identity == right.identity &&
            left.material == right.material &&
            left.liquidBackend == right.liquidBackend &&
            left.provider == right.provider &&
            left.shape == right.shape &&
            close(left.x, right.x) && close(left.y, right.y) &&
            close(left.width, right.width) && close(left.height, right.height) &&
            close(left.cornerRadius, right.cornerRadius) &&
            close(left.topLeftRadius, right.topLeftRadius) &&
            close(left.topRightRadius, right.topRightRadius) &&
            close(left.bottomRightRadius, right.bottomRightRadius) &&
            close(left.bottomLeftRadius, right.bottomLeftRadius) &&
            left.squircleAmount == right.squircleAmount &&
            left.squirclePower == right.squirclePower &&
            left.notchAmount == right.notchAmount &&
            close(left.notchDepth, right.notchDepth) &&


            left.liquidRefraction == right.liquidRefraction &&
            left.liquidBlur == right.liquidBlur &&
            left.liquidRim == right.liquidRim &&
            left.liquidRimAnimated == right.liquidRimAnimated &&
            left.liquidDispersion == right.liquidDispersion &&
            left.liquidTint.red == right.liquidTint.red &&
            left.liquidTint.green == right.liquidTint.green &&
            left.liquidTint.blue == right.liquidTint.blue &&
            left.liquidTint.alpha == right.liquidTint.alpha &&
            left.liquidPreserveBackdropColour == right.liquidPreserveBackdropColour &&
            left.contourCount == right.contourCount &&
            left.hasExclusion == right.hasExclusion &&
            left.clipRawBackdropToShape == right.clipRawBackdropToShape &&
            left.paintCapGradient == right.paintCapGradient &&
            left.contentCapGradient == right.contentCapGradient &&
            left.capGradient == right.capGradient && left.capColour == right.capColour &&
            left.viewportRect == right.viewportRect && left.viewportFade == right.viewportFade &&
            std::memcmp(left.contours.data(), right.contours.data(),
                sizeof(left.contours)) == 0 &&
            (!left.hasExclusion || std::memcmp(&left.exclusion,
                &right.exclusion, sizeof(left.exclusion)) == 0) &&
            close(left.verticalStart, right.verticalStart) &&
            std::abs(left.opacity - right.opacity) <= 0.002f &&
            close(left.blurRadius, right.blurRadius) &&
            close(left.saturation, right.saturation) &&
            close(left.tint.red, right.tint.red) &&
            close(left.tint.green, right.tint.green) &&
            close(left.tint.blue, right.tint.blue) &&
            close(left.tint.alpha, right.tint.alpha);
    }

inline void set_content_cap_gradient(SystemBackdropRegion& region, const ShapeStyleComponent* style)
{
    region.contentCapGradient = false;
    if (!style || region.paintCapGradient || style->color0.a < 1.0f) return;
    if (style->opaque_paint())
    {
        region.contentCapGradient = true;
        region.capGradient = { 1.0f, 1.0f, 0.0f, 1.0f };
    }
    else if (style->fill == Renderer2DFill::eLinearGradient &&
        style->gradientStart.x == style->gradientEnd.x &&
        style->gradientEnd.y > style->gradientStart.y)
    {
        region.contentCapGradient = true;
        region.capGradient = { style->color0.a, style->color1.a,
            style->gradientStart.y, style->gradientEnd.y };
    }
}

inline std::vector<SystemBackdropRegion> collect_backdrop_regions(
    Renderer2DScene& scene, double renderTimeSeconds, glm::uvec2 renderExtent, glm::uvec2 outputExtent)
{
    struct OrderedBackdropRegion
    {
        entt::entity entity = entt::null;
        SystemBackdropRegion region = {};
        Renderer2DShapeVisualState visual = {};
    };
    std::vector<OrderedBackdropRegion> orderedRegions;
    entt::registry& registry = scene.registry();
    auto view = registry.view<
        const Transform2DComponent,
        const ShapeComponent,
        const SystemBackdropComponent,
        const RenderLayer2DComponent>();
    orderedRegions.reserve(view.size_hint());
    const float outputScaleX = renderExtent.x > 0u ?
        static_cast<float>(outputExtent.x) / static_cast<float>(renderExtent.x) : 1.0f;
    const float outputScaleY = renderExtent.y > 0u ?
        static_cast<float>(outputExtent.y) / static_cast<float>(renderExtent.y) : 1.0f;
    view.each([&](
        entt::entity entity,
        const Transform2DComponent& transform,
        const ShapeComponent& shape,
        const SystemBackdropComponent& backdrop,
        const RenderLayer2DComponent& layer) {
        if (!layer.visible ||
            (backdrop.region.material != GlassMaterial::eSystemGlass &&
             backdrop.region.material != GlassMaterial::eLiquid) ||
            std::abs(transform.rotationRadians) > 0.0001f ||
            glm::length(transform.rotation3DRadians) > 0.0001f)
        {
            return;
        }
        const std::optional<Renderer2DShapeVisualState> visual =
            scene.resolved_shape_visual_state(
                entity,
                renderTimeSeconds);
        if (!visual)
        {
            return;
        }
        const glm::vec2 framebufferSize {
            visual->rect.z,
            visual->rect.w
        };
        const glm::vec2 topLeft {
            visual->rect.x,
            visual->rect.y
        };
        if (framebufferSize.x <= 0.0f || framebufferSize.y <= 0.0f)
        {
            return;
        }

        SystemBackdropRegion region = backdrop.region;
        region.identity = static_cast<std::uint64_t>(entt::to_integral(entity)) + 1u;
        region.opacity = std::clamp(
            region.opacity * visual->opacity,
            0.0f,
            1.0f);
        region.x = topLeft.x * outputScaleX;
        region.y = topLeft.y * outputScaleY;
        region.width = framebufferSize.x * outputScaleX;
        region.height = framebufferSize.y * outputScaleY;
        const float shapeScale = std::max(outputScaleX, outputScaleY);
        if (region.deriveShapeFromEntity)
        {
            if (region.material == GlassMaterial::eLiquid)
                set_content_cap_gradient(region, registry.try_get<ShapeStyleComponent>(entity));
            const glm::vec4 radii = ui_layout_corner_radii(registry, entity, shape, framebufferSize) * shapeScale;


            region.cornerRadius = shape.customCornerRadii ?
                0.0f :
                shape.corner_radius_for_size(framebufferSize) * shapeScale;
            region.topLeftRadius = radii.x;
            region.topRightRadius = radii.y;
            region.bottomRightRadius = radii.z;
            region.bottomLeftRadius = radii.w;
            region.squircleAmount = shape.squircleAmount;
            region.squirclePower = shape.squirclePower;
            region.notchAmount = shape.notchAmount;
            region.notchDepth = shape.notchDepth * shapeScale;
            switch (shape.primitive)
            {
            case Renderer2DPrimitive::eRectangle:
                region.shape = SystemBackdropShape::eRectangle;
                break;
            case Renderer2DPrimitive::eEllipse:
                region.shape = SystemBackdropShape::eEllipse;
                break;
            case Renderer2DPrimitive::eSquircle:
                region.shape = SystemBackdropShape::eSquircle;
                break;
            case Renderer2DPrimitive::eNotchedSquircle:
                region.shape = SystemBackdropShape::eNotchedSquircle;
                break;
            case Renderer2DPrimitive::eLiquidBridge:
                region.shape = SystemBackdropShape::eLiquidBridge;
                break;
            default:
                region.shape = SystemBackdropShape::eRoundedRectangle;
                break;
            }
        }
        else
        {
            region.cornerRadius *= shapeScale;


            const auto radii = ui_layout_corner_radii(registry, entity, glm::vec4 {
                region.topLeftRadius, region.topRightRadius,
                region.bottomRightRadius, region.bottomLeftRadius }) * shapeScale;
            region.topLeftRadius = radii.x;
            region.topRightRadius = radii.y;
            region.bottomRightRadius = radii.z;
            region.bottomLeftRadius = radii.w;
        }
        orderedRegions.push_back({ entity, region, *visual });
    });

    const auto contourForRegion = [](const SystemBackdropRegion& region,
        float originX, float originY) {
        SystemBackdropRegion::Contour contour {};
        contour.x = region.x - originX;
        contour.y = region.y - originY;
        contour.width = region.width;
        contour.height = region.height;
        contour.cornerRadius = region.cornerRadius;
        contour.topLeftRadius = region.topLeftRadius;
        contour.topRightRadius = region.topRightRadius;
        contour.bottomRightRadius = region.bottomRightRadius;
        contour.bottomLeftRadius = region.bottomLeftRadius;
        contour.squircleAmount = region.squircleAmount;
        contour.squirclePower = region.squirclePower;
        contour.notchAmount = region.notchAmount;
        contour.notchDepth = region.notchDepth;
        contour.shape = static_cast<std::uint32_t>(region.shape);
        return contour;
    };
    const auto contourForEntity = [&](entt::entity entity, float originX,
        float originY) -> std::optional<SystemBackdropRegion::Contour> {
        const auto* shape = registry.try_get<ShapeComponent>(entity);
        const auto visual = scene.resolved_shape_visual_state(entity,
            renderTimeSeconds);
        if (!shape || !visual) return std::nullopt;
        SystemBackdropRegion source {};
        source.x = visual->rect.x * outputScaleX;
        source.y = visual->rect.y * outputScaleY;
        source.width = visual->rect.z * outputScaleX;
        source.height = visual->rect.w * outputScaleY;
        const float scale = std::max(outputScaleX, outputScaleY);
        const glm::vec2 visualSize { visual->rect.z, visual->rect.w };
        const auto radii = ui_layout_corner_radii(registry, entity, *shape, visualSize) * scale;
        source.cornerRadius = shape->customCornerRadii ? 0.0f :
            shape->corner_radius_for_size(visualSize) * scale;
        source.topLeftRadius = radii.x;
        source.topRightRadius = radii.y;
        source.bottomRightRadius = radii.z;
        source.bottomLeftRadius = radii.w;
        source.squircleAmount = shape->squircleAmount;
        source.squirclePower = shape->squirclePower;
        source.notchAmount = shape->notchAmount;
        source.notchDepth = shape->notchDepth * scale;
        switch (shape->primitive)
        {
        case Renderer2DPrimitive::eRectangle: source.shape = SystemBackdropShape::eRectangle; break;
        case Renderer2DPrimitive::eEllipse: source.shape = SystemBackdropShape::eEllipse; break;
        case Renderer2DPrimitive::eSquircle: source.shape = SystemBackdropShape::eSquircle; break;
        case Renderer2DPrimitive::eNotchedSquircle: source.shape = SystemBackdropShape::eNotchedSquircle; break;
        case Renderer2DPrimitive::eLiquidBridge: source.shape = SystemBackdropShape::eLiquidBridge; break;
        default: source.shape = SystemBackdropShape::eRoundedRectangle; break;
        }
        return contourForRegion(source, originX, originY);
    };

    for (auto& entry : orderedRegions)
    {
        const auto* cutout = registry.try_get<ShapeCutout2DComponent>(entry.entity);
        if (!cutout || !cutout->affectBackdrop || cutout->source == entt::null ||
            !registry.valid(cutout->source)) continue;
        if (const auto exclusion = contourForEntity(cutout->source,
                entry.region.x, entry.region.y))
        {
            entry.region.exclusion = *exclusion;
            entry.region.hasExclusion = true;
        }
    }
    std::unordered_set<entt::entity> mergedParticipants;
    for (auto& owner : orderedRegions)
    {
        const auto* group = registry.try_get<SystemBackdropUnionComponent>(owner.entity);
        if (!group || owner.region.material != GlassMaterial::eLiquid) continue;
        std::array<const OrderedBackdropRegion*, 3> participants {};
        std::size_t count = 0u;
        for (const auto entity : group->participants)
        {
            if (entity == entt::null || mergedParticipants.count(entity)) continue;
            const auto found = std::find_if(orderedRegions.begin(), orderedRegions.end(),
                [entity](const auto& entry) { return entry.entity == entity; });
            if (found != orderedRegions.end() &&
                found->region.material == owner.region.material &&
                found->region.liquidBackend == owner.region.liquidBackend &&
                std::none_of(participants.begin(), participants.begin() + count,
                    [entity](const auto* entry) { return entry->entity == entity; }))
                participants[count++] = &*found;
        }
        if (count < 2u || std::none_of(participants.begin(), participants.begin() + count,
                [&](const auto* entry) { return entry->entity == owner.entity; })) continue;
        float left = std::numeric_limits<float>::max();
        float top = left;
        float right = std::numeric_limits<float>::lowest();
        float bottom = right;
        for (std::size_t index = 0u; index < count; ++index)
        {
            const auto& region = participants[index]->region;
            float flare = 0.0f;
            if (region.shape == SystemBackdropShape::eNotchedSquircle)
            {
                const float progress = std::clamp((region.notchAmount - 0.85f) / 0.15f, 0.0f, 1.0f);
                const float depth = region.notchDepth > 0.5f ? region.notchDepth :
                    std::clamp(region.height * 0.62f, 0.0f, 92.0f);
                flare = std::ceil(std::clamp(depth * 0.18f, 0.0f, region.height * 0.5f) *
                    progress * progress);
            }
            left = std::min(left, region.x - flare);
            top = std::min(top, region.y);
            right = std::max(right, region.x + region.width + flare);
            bottom = std::max(bottom, region.y + region.height);
        }
        auto merged = owner.region;
        merged.x = left;
        merged.y = top;
        merged.width = right - left;
        merged.height = bottom - top;
        merged.shape = SystemBackdropShape::eRectangle;
        merged.verticalStart = 0.0f;
        merged.hasExclusion = false;
        merged.contourCount = static_cast<std::uint32_t>(count);
        merged.paintCapGradient = group->paintCapGradient;
        merged.contentCapGradient = false;
        merged.capGradient = group->capGradient;
        merged.capColour = group->capColour;
        for (std::size_t index = 0u; index < count; ++index)
        {
            merged.contours[index] = contourForRegion(participants[index]->region, left, top);
            if (participants[index]->entity != owner.entity)
                mergedParticipants.insert(participants[index]->entity);
        }
        owner.region = merged;
    }
    orderedRegions.erase(std::remove_if(orderedRegions.begin(), orderedRegions.end(),
        [&](const auto& entry) { return mergedParticipants.count(entry.entity) != 0u; }),
        orderedRegions.end());




    std::stable_sort(
        orderedRegions.begin(),
        orderedRegions.end(),
        [](const OrderedBackdropRegion& left, const OrderedBackdropRegion& right) {
            const auto& a = left.visual;
            const auto& b = right.visual;
            if (a.alwaysOnTop != b.alwaysOnTop) return b.alwaysOnTop;
            if (a.stackLayer != b.stackLayer) return a.stackLayer < b.stackLayer;
            if (a.stackOrder != b.stackOrder) return a.stackOrder < b.stackOrder;
            if (a.layer != b.layer) return a.layer < b.layer;
            if (a.order != b.order) return a.order < b.order;
            return entt::to_integral(left.entity) < entt::to_integral(right.entity);
        });
    std::vector<SystemBackdropRegion> regions;
    regions.reserve(orderedRegions.size());
    for (const OrderedBackdropRegion& entry : orderedRegions)
    {
        auto fade = entry.visual.viewportFade;
        fade.rect *= glm::vec4(outputScaleX, outputScaleY, outputScaleX, outputScaleY);
        fade.topHeight *= outputScaleY;
        fade.bottomHeight *= outputScaleY;
        const auto clip = entry.visual.clipRect * glm::vec4(outputScaleX, outputScaleY, outputScaleX, outputScaleY);
        auto clipped = renderer2d_clip_backdrop_region(entry.region, clip, fade);
        regions.insert(regions.end(), clipped.begin(), clipped.end());
    }
    return regions;
}
}
