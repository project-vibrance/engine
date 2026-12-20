#pragma once

#include <vibranceUI/particles/particles2d.h>
#include <vibranceUI/renderer/common/renderer2d_components.h>

namespace vibrance
{
struct ParticleLayerOptions2D
{
    entt::entity parent = entt::null;
    glm::vec2 origin { 0.0f };
    glm::vec2 scale { 1.0f };
    std::int32_t layer = 0;
    std::uint32_t order = 0;
    ParticleEmitterId2D emitter = 0;
    Renderer2DPrimitive primitive = Renderer2DPrimitive::eEllipse;
    ShapeStyleComponent style;
    Media2DHandle sprite;
    Media2DFit spriteFit = Media2DFit::eContain;
};

VIBRANCE_ENGINE_API entt::entity create_particle_layer_2d(Renderer2DScene& scene,
    const ParticleLayerOptions2D& options = {});
VIBRANCE_ENGINE_API bool set_particle_layer_transform_2d(Renderer2DScene& scene, entt::entity layer,
    glm::vec2 origin, glm::vec2 scale);
VIBRANCE_ENGINE_API bool sync_particle_layer_2d(Renderer2DScene& scene, entt::entity layer,
    const ParticleSystem2D& system, glm::vec2 parallax = glm::vec2(0.0f));
VIBRANCE_ENGINE_API bool destroy_particle_layer_2d(Renderer2DScene& scene, entt::entity layer);
}
