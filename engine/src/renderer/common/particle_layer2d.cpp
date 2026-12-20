#include <vibranceUI/renderer/common/particle_layer2d.h>

#include <cmath>
#include <vector>

namespace vibrance
{
namespace
{
struct ParticleLayer
{
    ParticleLayerOptions2D options;
    std::vector<entt::entity> slots;
    std::size_t visibleCount = 0;
};

bool finite(glm::vec2 value)
{
    return std::isfinite(value.x) && std::isfinite(value.y);
}

entt::entity create_slot(Renderer2DScene& scene, entt::entity parent, const ParticleLayerOptions2D& options,
    std::size_t order)
{
    const auto slot = options.sprite.valid()
        ? scene.create_media({}, {}, options.sprite, options.spriteFit)
        : scene.create_shape({}, {}, options.style, options.primitive);
    auto& registry = scene.registry();
    registry.emplace<Parent2DComponent>(slot, Parent2DComponent { parent });
    registry.emplace<InputTransparent2DComponent>(slot);
    registry.get<RenderLayer2DComponent>(slot) = { options.layer, static_cast<std::uint32_t>(order) };
    registry.get<Renderer2DCacheComponent>(slot).mode = Renderer2DCacheMode::eDynamic;
    registry.get<Transform2DComponent>(slot).origin = glm::vec2(.5f);
    return slot;
}

bool update_slot(entt::registry& registry, entt::entity slot, const ParticleLayerOptions2D& options,
    const Particle2D& particle, glm::vec2 position, glm::vec2 size, glm::vec4 colour)
{
    auto& layer = registry.get<RenderLayer2DComponent>(slot);
    auto& transform = registry.get<Transform2DComponent>(slot);
    bool changed = !layer.visible || transform.position != position || transform.rotationRadians != particle.rotation;
    layer.visible = true;
    transform.position = position;
    transform.rotationRadians = particle.rotation;

    if (auto* sprite = registry.try_get<Media2DComponent>(slot))
    {
        changed |= sprite->size != size || sprite->tint != colour;
        sprite->size = size;
        sprite->set_tint(colour);
    }
    else
    {
        auto& shape = registry.get<ShapeComponent>(slot);
        auto& style = registry.get<ShapeStyleComponent>(slot);
        auto outline = options.style.outlineColor;
        outline.a *= colour.a;
        const auto startColour = colour * options.style.color0;
        const auto endColour = colour * options.style.color1;
        changed |= shape.size != size || style.color0 != startColour || style.color1 != endColour ||
            style.outlineColor != outline;
        shape.size = size;
        style.color0 = startColour;
        style.color1 = endColour;
        style.outlineColor = outline;
    }
    return changed;
}
}

entt::entity create_particle_layer_2d(Renderer2DScene& scene, const ParticleLayerOptions2D& options)
{
    auto& registry = scene.registry();
    if ((options.parent != entt::null && !registry.valid(options.parent)) ||
        !finite(options.origin) || !finite(options.scale) || options.scale.x <= 0.0f || options.scale.y <= 0.0f)
        return entt::null;

    ShapeStyleComponent invisible;
    invisible.set_color(glm::vec4(0.0f));
    const auto layer = scene.create_shape({}, {}, invisible);
    registry.get<RenderLayer2DComponent>(layer) = { options.layer, options.order };
    auto& cache = registry.get<Renderer2DCacheComponent>(layer);
    cache.mode = Renderer2DCacheMode::eDynamic;
    cache.propagateToChildren = true;
    registry.emplace<InputTransparent2DComponent>(layer);
    if (options.parent != entt::null)
        registry.emplace<Parent2DComponent>(layer, Parent2DComponent { options.parent });
    registry.emplace<ParticleLayer>(layer, ParticleLayer { options });
    return layer;
}

bool set_particle_layer_transform_2d(Renderer2DScene& scene, entt::entity layer, glm::vec2 origin, glm::vec2 scale)
{
    auto& registry = scene.registry();
    if (!registry.valid(layer) || !finite(origin) || !finite(scale) || scale.x <= 0.0f || scale.y <= 0.0f)
        return false;
    auto* state = registry.try_get<ParticleLayer>(layer);
    if (!state) return false;
    state->options.origin = origin;
    state->options.scale = scale;
    return true;
}

bool sync_particle_layer_2d(Renderer2DScene& scene, entt::entity layer,
    const ParticleSystem2D& system, glm::vec2 parallax)
{
    auto& registry = scene.registry();
    if (!registry.valid(layer) || !finite(parallax)) return false;
    auto* state = registry.try_get<ParticleLayer>(layer);
    if (!state) return false;
    const auto& options = state->options;
    if (options.parent != entt::null && !registry.valid(options.parent))
    {
        scene.destroy_entity_tree(layer);
        return false;
    }

    std::size_t visible = 0;
    bool changed = false;
    for (const auto& particle : system.particles())
    {
        if (options.emitter != 0 && particle.emitter != options.emitter) continue;
        const auto position = options.origin + (particle.position + parallax * particle.depth) * options.scale;
        const auto size = particle.diameter() * options.scale;
        const auto colour = particle.colour();
        if (!finite(position) || !finite(size) || size.x <= 0.0f || size.y <= 0.0f || colour.a <= 0.0f) continue;

        if (visible == state->slots.size()) state->slots.push_back(entt::null);
        auto& slot = state->slots[visible];
        if (!registry.valid(slot)) slot = create_slot(scene, layer, options, visible);
        changed |= update_slot(registry, slot, options, particle, position, size, colour);
        ++visible;
    }

    for (auto index = visible; index < state->visibleCount; ++index)
    {
        const auto slot = state->slots[index];
        if (!registry.valid(slot)) continue;
        registry.get<RenderLayer2DComponent>(slot).visible = false;
        changed = true;
    }
    state->visibleCount = visible;
    if (changed) scene.mark_dirty(layer);
    return true;
}

bool destroy_particle_layer_2d(Renderer2DScene& scene, entt::entity layer)
{
    return scene.registry().valid(layer) && scene.registry().all_of<ParticleLayer>(layer) &&
        scene.destroy_entity_tree(layer);
}
}
