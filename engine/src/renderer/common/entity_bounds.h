// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace vibrance::renderer
{
    using EntityBounds = std::pair<entt::entity, glm::uvec4>;

    inline glm::uvec4 union_entity_rect(glm::uvec4 left, glm::uvec4 right)
    {
        if (left.z == 0u || left.w == 0u) return right;
        if (right.z == 0u || right.w == 0u) return left;
        const auto x = std::min(left.x, right.x);
        const auto y = std::min(left.y, right.y);
        const auto endX = std::max(left.x + left.z, right.x + right.z);
        const auto endY = std::max(left.y + left.w, right.y + right.w);
        return { x, y, endX - x, endY - y };
    }



    inline void coalesce_entity_bounds(std::vector<EntityBounds>& bounds)
    {
        std::sort(bounds.begin(), bounds.end(), [](const auto& left, const auto& right) {
            return entt::to_integral(left.first) < entt::to_integral(right.first);
        });
        std::size_t count = 0u;
        for (const auto& entry : bounds)
        {
            if (entry.first == entt::null || entry.second.z == 0u || entry.second.w == 0u)
                continue;
            if (count > 0u && bounds[count - 1u].first == entry.first)
                bounds[count - 1u].second = union_entity_rect(bounds[count - 1u].second, entry.second);
            else
                bounds[count++] = entry;
        }
        bounds.resize(count);
    }



    struct BackdropDependency
    {
        glm::uvec4 reads { 0u };
        glm::uvec4 writes { 0u };
    };

    inline bool entity_rects_overlap(glm::uvec4 left, glm::uvec4 right)
    {
        return left.z != 0u && left.w != 0u && right.z != 0u && right.w != 0u &&
            left.x < right.x + right.z && right.x < left.x + left.z &&
            left.y < right.y + right.w && right.y < left.y + left.w;
    }

    inline glm::uvec4 include_backdrop_damage(glm::uvec4 damage,
        std::span<const BackdropDependency> dependencies)
    {
        for (glm::uvec4 before { 0u }; damage != before;)
        {
            before = damage;
            for (const auto& dependency : dependencies)
                if (entity_rects_overlap(damage, dependency.reads))
                    damage = union_entity_rect(damage, dependency.writes);
        }
        return damage;
    }

    template <typename IncludeBounds, typename DamagePending>
    void collect_entity_damage(const std::vector<EntityBounds>& current,
        const std::vector<EntityBounds>& previous,
        IncludeBounds&& include, DamagePending&& damagePending)
    {
        std::size_t currentIndex = 0u;
        std::size_t previousIndex = 0u;
        while (currentIndex < current.size() || previousIndex < previous.size())
        {
            if (previousIndex == previous.size() ||
                (currentIndex < current.size() &&
                    entt::to_integral(current[currentIndex].first) <
                        entt::to_integral(previous[previousIndex].first)))
            {
                include(current[currentIndex++]);
            }
            else if (currentIndex == current.size() ||
                entt::to_integral(previous[previousIndex].first) <
                    entt::to_integral(current[currentIndex].first))
            {
                include(previous[previousIndex++]);
            }
            else
            {
                const auto& now = current[currentIndex++];
                const auto& before = previous[previousIndex++];
                const bool moved = now.second != before.second;
                if (moved || damagePending(now.first))
                {
                    include(now);
                    if (moved) include(before);
                }
            }
        }
    }
}
