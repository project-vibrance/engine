#pragma once

#include <entt/entt.hpp>
#include <vibranceUI/particles/particles2d.h>
#include <array>
#include <optional>

class Engine;
class Renderer2DScene;
class UiBuilder;
struct GLFWwindow;

namespace vibrance
{
class VIBRANCE_ENGINE_API UiSnowfall
{
public:
    UiSnowfall();
    void build(UiBuilder& ui, entt::entity panel, int layer, bool dark = false);
    void clear(Renderer2DScene& scene);
    void tick(Engine& engine, GLFWwindow* window, double now);
    void tick(Engine& engine, GLFWwindow* window, double now, float subBassLevel);
    bool ready(double now) const;
    void update(Renderer2DScene& scene, double now, bool active, std::optional<glm::vec2> cursor);
    void update(Renderer2DScene& scene, double now, bool active, std::optional<glm::vec2> cursor, float subBassLevel);

private:
    void configure_emitters();

    ParticleSystem2D particles;
    std::array<ParticleEmitterId2D, 3> emitters {};
    entt::entity layer = entt::null;
    entt::entity parent = entt::null;
    glm::vec2 origin { 0.0f };
    glm::vec2 bounds { 1.0f };
    glm::vec2 scale { 1.0f };
    glm::vec2 parallax { 0.0f };
    std::optional<glm::vec2> previousCursor;
    double lastUpdate = 0.0;
    int paintLayer = 0;
    bool darkTheme = false;
};
}
