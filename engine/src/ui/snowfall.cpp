#include <vibranceUI/ui/snowfall.h>

#include <vibranceUI/glfw/window.h>
#include <vibranceUI/renderer/common/particle_layer2d.h>
#include <vibranceUI/renderer/renderer.h>
#include <vibranceUI/ui/builder.h>
#include <algorithm>
#include <cmath>
#include <random>

namespace vibrance
{
namespace
{
constexpr double foregroundInterval = 1.0 / 60.0;
constexpr double backgroundInterval = .08;
constexpr double scheduleTolerance = .00075;
constexpr float padding = 18.0f;
constexpr float drag = 3.5f;
constexpr std::size_t maximumFlakes = 40;
constexpr double particleStepSeconds = 1.0 / 120.0;
constexpr unsigned normalSubsteps = 8u;
constexpr unsigned maximumSpeed = 3u;
}

UiSnowfall::UiSnowfall()
    : particles(ParticleSystemOptions2D {
        .capacity = maximumFlakes,
        .stepSeconds = particleStepSeconds,
        .maximumSubsteps = normalSubsteps * maximumSpeed,
        .seed = std::random_device{}()
    })
{}

void UiSnowfall::build(UiBuilder& ui, entt::entity panel, int zLayer, bool dark)
{
    auto& scene = ui.scene();
    const auto rect = ui_entity_framebuffer_rect(ui.registry(), panel);
    const glm::vec2 nextOrigin { rect.x, rect.y };
    const auto nextScale = ui.scale().factor;
    const auto size = glm::max(glm::vec2(rect.z, rect.w) / nextScale, glm::vec2(1.0f));
    const bool rebalance = emitters.front() == 0 || glm::any(glm::greaterThan(glm::abs(size - bounds), glm::vec2(5.0f)));
    const bool moved = nextOrigin != origin || nextScale != scale;
    if (rebalance)
    {
        particles.transform_positions(size / bounds);
        bounds = size;
        configure_emitters();
    }

    origin = nextOrigin;
    scale = nextScale;
    if (parent == panel && zLayer == paintLayer && dark == darkTheme &&
        set_particle_layer_transform_2d(scene, layer, origin, scale))
    {
        if (moved || rebalance) sync_particle_layer_2d(scene, layer, particles, parallax);
        return;
    }

    destroy_particle_layer_2d(scene, layer);
    parent = panel;
    paintLayer = zLayer;
    darkTheme = dark;
    previousCursor.reset();

    ParticleLayerOptions2D options;
    options.parent = panel;
    options.origin = origin;
    options.scale = scale;
    options.layer = zLayer;
    const glm::vec4 fill = dark ? glm::vec4(.94f, .98f, 1.0f, 1.0f) : glm::vec4(.69f, .82f, .95f, 1.0f);
    options.style.set_color(fill);
    options.style.outlineColor = dark ? glm::vec4(.61f, .80f, .97f, .85f) : glm::vec4(.32f, .52f, .73f, .90f);
    options.style.outlineWidth = scaled_scalar(.9f, ui.scale());
    layer = create_particle_layer_2d(scene, options);
    sync_particle_layer_2d(scene, layer, particles, parallax);
}

void UiSnowfall::clear(Renderer2DScene& scene)
{
    destroy_particle_layer_2d(scene, layer);
    layer = parent = entt::null;
    previousCursor.reset();
    lastUpdate = 0.0;
}

void UiSnowfall::tick(Engine& engine, GLFWwindow* window, double now)
{
    tick(engine, window, now, 0.0f);
}

void UiSnowfall::tick(Engine& engine, GLFWwindow* window, double now, float subBassLevel)
{
    if (!ready(now)) return;
    const bool visible = window && glfwGetWindowAttrib(window, GLFW_VISIBLE) &&
        !glfwGetWindowAttrib(window, GLFW_ICONIFIED);
    if (!visible)
    {
        update(engine.renderer2d_scene(), now, false, {});
        return;
    }
    const bool hovered = glfw_window_hovered(window);
    if (!hovered && !glfw_window_focused(window) && now - lastUpdate < backgroundInterval) return;
    const auto pointer = glfw_ui_pointer_sample(window, &engine, hovered);
    update(engine.renderer2d_scene(), now, pointer.renderWidth > 0 && pointer.renderHeight > 0,
        pointer.hasPoint ? std::optional(pointer.point) : std::nullopt, subBassLevel);
}

bool UiSnowfall::ready(double now) const
{
    return layer != entt::null && now - lastUpdate >= foregroundInterval - scheduleTolerance;
}

void UiSnowfall::update(Renderer2DScene& scene, double now, bool active, std::optional<glm::vec2> cursor)
{
    update(scene, now, active, cursor, 0.0f);
}

void UiSnowfall::update(Renderer2DScene& scene, double now, bool active,
    std::optional<glm::vec2> cursor, float subBassLevel)
{
    const double seconds = std::clamp(now - lastUpdate, 0.0, backgroundInterval);
    lastUpdate = now;
    particles.set_paused(!active);
    if (!active)
    {
        previousCursor.reset();
        return;
    }

    if (cursor) *cursor = (*cursor - origin) / scale;
    const auto start = previousCursor.value_or(cursor.value_or(glm::vec2(0.0f)));
    const auto movement = cursor.value_or(start) - start;
    const auto travelSquared = glm::dot(movement, movement);
    if (cursor && travelSquared > .5f)
    {
        particles.apply_impulse(vibrance::ParticleField2D {
            .shape = vibrance::ParticleFieldShape2D::eSegment,
            .start = start,
            .end = *cursor,
            .vector = movement * std::min(8.0f, 180.0f / std::sqrt(travelSquared)),
            .radius = 70.0f,
            .depthResponse = { .25f, 1.0f }
        });
    }
    previousCursor = cursor;

    const auto target = cursor ? glm::clamp((glm::vec2(.5f) - *cursor / bounds) * 34.0f,
        glm::vec2(-17.0f), glm::vec2(17.0f)) : glm::vec2(0.0f);
    parallax += (target - parallax) * static_cast<float>(seconds * 7.0);
    const vibrance::ParticleField2D breeze {
        .vector = { std::sin(static_cast<float>(now) * .8f) * 7.0f * drag, 0.0f },
        .depthResponse = { .25f, 1.0f }
    };
    const float bass = std::isfinite(subBassLevel) ? std::clamp(subBassLevel, 0.0f, 1.0f) : 0.0f;
    const double simulationSeconds = std::min(seconds, particleStepSeconds * normalSubsteps);
    particles.advance(simulationSeconds * (1.0 + (maximumSpeed - 1u) * bass), std::span(&breeze, 1));
    vibrance::sync_particle_layer_2d(scene, layer, particles, parallax);
}

void UiSnowfall::configure_emitters()
{
    particles.set_bounds({
        { -padding, -padding * 3.0f }, bounds + padding,
        ParticleBoundary2D::eWrap, ParticleBoundary2D::eKill
    });
    const auto count = static_cast<std::size_t>(
        std::clamp(bounds.x * bounds.y / 19000.0f, 12.0f, static_cast<float>(maximumFlakes)));
    const float width = bounds.x * .5f;
    for (std::size_t index = 0; index < emitters.size(); ++index)
    {
        const float depth = static_cast<float>(index) / static_cast<float>(emitters.size());
        const float nearer = depth + 1.0f / static_cast<float>(emitters.size());
        const float speed = 21.0f + 38.0f * depth;
        const float crossingTime = (bounds.y + padding * 2.5f) / speed;
        const std::size_t flakes = count / emitters.size() + (index < count % emitters.size() ? 1u : 0u);
        ParticleEmitter2D emitter;
        emitter.region = { ParticleSpawnShape2D::eBox, { width, -padding * 1.5f }, { width, padding * .5f } };
        emitter.velocity = { { -8.0f, speed * .85f }, { 8.0f, speed * 1.15f } };
        emitter.acceleration = { 0.0f, speed * drag };
        emitter.drag = drag;
        emitter.lifetime = { crossingTime + 1.0f, crossingTime + 4.0f };
        emitter.diameter = { 3.1f + depth * 4.4f, 3.9f + nearer * 4.4f };
        emitter.depth = { .25f + depth * .75f, .25f + nearer * .75f };
        emitter.startColour = emitter.endColour = { 1.0f, 1.0f, 1.0f, .72f + .23f * depth };
        emitter.particlesPerSecond = static_cast<float>(flakes) / crossingTime;
        auto& id = emitters[index];
        if (id != 0)
        {
            particles.configure_emitter(id, emitter);
        }
        else
        {
            id = particles.add_emitter(emitter);
            const ParticleRegion2D scattered { ParticleSpawnShape2D::eBox, bounds * .5f, bounds * .5f };
            particles.burst(id, flakes, &scattered);
        }
    }
}
}
