#include <vibranceUI/renderer/common/particle_layer2d.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace vibrance;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

bool near(float left, float right)
{
    return std::abs(left - right) < .001f;
}

ParticleSystemOptions2D test_options(std::size_t capacity)
{
    return { .capacity = capacity, .stepSeconds = .01, .maximumSubsteps = 10, .seed = 32 };
}

void test_emission()
{
    ParticleSystem2D system(test_options(3));
    ParticleEmitter2D emitter;
    emitter.particlesPerSecond = 25.0f;
    emitter.lifetime = { .12f, .12f };
    const auto primary = system.add_emitter(emitter);
    const auto secondary = system.add_emitter({});
    require(primary != secondary && system.burst(secondary, 2) == 2, "Independent emitters must share the system pool.");
    require(system.advance(.035) == 3 && system.particles().size() == 2, "Emission should carry fractional counts.");
    require(system.advance(.005) == 1 && system.particles().size() == 3 && system.particles().back().emitter == primary,
        "Continuous emission should use the elapsed simulation time.");
    require(system.burst(secondary, 1000) == 0, "Bursts must respect the global capacity.");
    require(system.remove_emitter(primary) && !system.configure_emitter(primary, emitter),
        "Removed emitter IDs should be invalid.");
    require(system.advance(10.0) == 10 && system.particles().size() == 3,
        "Long stalls should have bounded catch-up and should not free unexpired particles.");
    system.advance(.03);
    require(system.particles().size() == 2, "Existing particles should expire after their emitter is removed.");
    system.set_paused(true);
    const auto age = system.particles().front().age;
    require(system.advance(1.0) == 0 && system.particles().front().age == age, "Pausing should freeze the system clock.");
    system.reset();
    require(system.particles().empty() && system.burst(secondary, 1) == 1,
        "Reset should clear live particles and preserve emitter definitions.");
}

void test_regions_and_appearance()
{
    ParticleSystem2D system(test_options(16));
    ParticleEmitter2D emitter;
    emitter.region = { ParticleSpawnShape2D::eDisc, { 20.0f, 30.0f }, { 10.0f, 5.0f } };
    emitter.lifetime = { .2f, .2f };
    emitter.diameter = { 6.0f, 6.0f };
    emitter.endSizeScale = .5f;
    emitter.angularVelocity = { 5.0f, 5.0f };
    const auto id = system.add_emitter(emitter);
    system.burst(id, 16);
    const auto position = system.particles().front().position;
    for (const auto& particle : system.particles())
    {
        const auto relative = (particle.position - emitter.region.centre) / emitter.region.halfExtent;
        require(glm::dot(relative, relative) <= 1.0f, "Disc emission must distribute within the ellipse.");
    }
    require(system.particles().back().position != position, "The emitter must randomise positions.");
    system.reset();
    system.burst(id, 1);
    require(system.particles().front().position == position, "A reset should restore the seeded sequence.");
    system.advance(.10);
    const auto& particle = system.particles().front();
    require(near(particle.diameter(), 4.5f) && near(particle.colour().a, .5f) && near(particle.rotation, .5f),
        "Particle diameter, colour and rotation should advance with age.");
}

void test_fields_and_bounds()
{
    ParticleSystem2D system(test_options(4));
    ParticleEmitter2D emitter;
    emitter.startColour = emitter.endColour = glm::vec4(1.0f);
    const auto id = system.add_emitter(emitter);
    const ParticleRegion2D nearRegion { .centre = { 5.0f, 5.0f } };
    const ParticleRegion2D farRegion { .centre = { 5.0f, 80.0f } };
    system.burst(id, 1, &nearRegion);
    system.burst(id, 1, &farRegion);
    system.apply_impulse({
        .shape = ParticleFieldShape2D::eSegment,
        .start = { -30.0f, 0.0f }, .end = { 40.0f, 0.0f }, .vector = { 100.0f, 0.0f }, .radius = 25.0f
    });
    require(system.particles()[0].velocity.x > 80.0f && system.particles()[1].velocity.x == 0.0f,
        "A swept field should affect only particles within its radius.");
    const ParticleField2D attractor {
        .shape = ParticleFieldShape2D::ePoint, .start = { 10.0f, 80.0f }, .radius = 20.0f, .radialStrength = -100.0f
    };
    system.advance(.01, std::span(&attractor, 1));
    require(system.particles()[1].velocity.x > 0.0f, "A negative radial field should attract particles.");
    system.set_bounds({ { 0.0f, 0.0f }, { 10.0f, 10.0f }, ParticleBoundary2D::eWrap, ParticleBoundary2D::eKill });
    system.advance(.10);
    require(system.particles().size() == 1 && system.particles().front().position.x < 10.0f,
        "Boundaries should wrap one axis and remove particles beyond the other.");
    system.set_bounds({ { 0.0f, 0.0f }, { 10.0f, 10.0f }, ParticleBoundary2D::eBounce, ParticleBoundary2D::eNone });
    system.advance(.10);
    require(system.particles().front().velocity.x < 0.0f && system.particles().front().position.x <= 10.0f,
        "A bounce boundary should reflect position and velocity.");
}

void test_layer()
{
    Renderer2DScene scene;
    const auto panel = scene.create_shape({}, { 100.0f, 100.0f }, ShapeStyleComponent {});
    scene.enable_mask(panel);
    const auto layer = create_particle_layer_2d(scene, { .parent = panel, .origin = { 10.0f, 10.0f }, .layer = -3 });
    ParticleSystem2D system(test_options(2));
    ParticleEmitter2D emitter;
    emitter.region.centre = { 20.0f, 30.0f };
    const auto id = system.add_emitter(emitter);
    system.burst(id, 2);
    require(sync_particle_layer_2d(scene, layer, system, { 1.0f, 2.0f }), "The particle layer should sync.");
    auto& registry = scene.registry();
    entt::entity slot = entt::null;
    for (auto entity : registry.view<Parent2DComponent>())
    {
        if (registry.get<Parent2DComponent>(entity).parent == layer) slot = entity;
    }
    require(slot != entt::null &&
        registry.all_of<InputTransparent2DComponent>(slot) &&
        registry.get<Transform2DComponent>(slot).position == glm::vec2(31.0f, 42.0f) &&
        registry.get<RenderLayer2DComponent>(slot).layer == -3,
        "Particle visuals should inherit the mask, apply depth offset and preserve paint order.");
    const auto shapePlan = scene.build_render_plan(0.0, 0);
    require(std::ranges::any_of(shapePlan.shapes, [slot](const Renderer2DBatch& batch) {
        return batch.entity == slot && batch.layer == -3;
    }), "Particle shapes must appear in the shared dynamic render plan.");
    const auto frame = scene.frame_generation();
    sync_particle_layer_2d(scene, layer, system, { 1.0f, 2.0f });
    require(scene.frame_generation() == frame, "An unchanged particle scene should stay idle.");
    const auto cache = scene.cache_generation();
    system.transform_positions(glm::vec2(1.0f), { 4.0f, 0.0f });
    sync_particle_layer_2d(scene, layer, system, { 1.0f, 2.0f });
    require(scene.cache_generation() == cache && scene.frame_generation() == frame + 1,
        "Particle movement should invalidate only the particle layer.");
    system.reset();
    sync_particle_layer_2d(scene, layer, system);
    require(registry.valid(slot) && !registry.get<RenderLayer2DComponent>(slot).visible, "Unused slots should be kept hidden.");
    system.burst(id, 2);
    sync_particle_layer_2d(scene, layer, system);
    require(registry.get<RenderLayer2DComponent>(slot).visible, "Particle slots should be reused.");
    require(destroy_particle_layer_2d(scene, layer) && !registry.valid(slot), "Destroying a layer should release its slots.");

    ParticleLayerOptions2D spriteOptions;
    spriteOptions.sprite.id = 12;
    spriteOptions.sprite.pixelSize = { 32, 32 };
    spriteOptions.sprite.drawable = true;
    spriteOptions.emitter = id;
    const auto spriteLayer = create_particle_layer_2d(scene, spriteOptions);
    system.reset();
    const auto unrelated = system.add_emitter({});
    system.burst(id, 1);
    system.burst(unrelated, 1);
    sync_particle_layer_2d(scene, spriteLayer, system);
    const auto sprites = registry.view<Media2DComponent>();
    require(sprites.size() == 1 && sprites.get<Media2DComponent>(*sprites.begin()).mediaId == 12,
        "A sprite layer should draw only particles from its selected emitter.");
    const auto spritePlan = scene.build_render_plan(0.0, 0);
    require(spritePlan.media.size() == 1 && spritePlan.media.front().entity == *sprites.begin(),
        "Particle sprites must appear in the shared dynamic render plan.");
}
}

int main()
{
    try
    {
        test_emission();
        test_regions_and_appearance();
        test_fields_and_bounds();
        test_layer();
        return EXIT_SUCCESS;
    }
    catch (const std::exception& failure)
    {
        std::cerr << failure.what() << '\n';
        return EXIT_FAILURE;
    }
}
