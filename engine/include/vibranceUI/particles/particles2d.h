#pragma once

#include <vibranceUI/export.h>
#include <glm/glm.hpp>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

namespace vibrance
{
enum class ParticleSpawnShape2D { ePoint, eBox, eDisc };
enum class ParticleBoundary2D { eNone, eKill, eWrap, eBounce };
enum class ParticleFieldShape2D { eUniform, ePoint, eSegment };

using ParticleEmitterId2D = std::uint64_t;

template <class T>
struct ParticleRange
{
    T minimum {};
    T maximum {};
};

struct ParticleRegion2D
{
    ParticleSpawnShape2D shape = ParticleSpawnShape2D::ePoint;
    glm::vec2 centre { 0.0f };
    glm::vec2 halfExtent { 0.0f };
};

struct ParticleEmitter2D
{
    ParticleRegion2D region;
    ParticleRange<glm::vec2> velocity { glm::vec2(0.0f), glm::vec2(0.0f) };
    glm::vec2 acceleration { 0.0f };
    ParticleRange<float> lifetime { 1.0f, 1.0f };
    ParticleRange<float> diameter { 4.0f, 4.0f };
    ParticleRange<float> rotation {};
    ParticleRange<float> angularVelocity {};
    ParticleRange<float> depth { 1.0f, 1.0f };
    glm::vec4 startColour { 1.0f };
    glm::vec4 endColour { 1.0f, 1.0f, 1.0f, 0.0f };
    float endSizeScale = 1.0f;
    float particlesPerSecond = 0.0f;
    float drag = 0.0f;
    bool emitting = true;
};

struct ParticleBounds2D
{
    glm::vec2 minimum { 0.0f };
    glm::vec2 maximum { 0.0f };
    ParticleBoundary2D horizontal = ParticleBoundary2D::eNone;
    ParticleBoundary2D vertical = ParticleBoundary2D::eNone;
};

struct ParticleField2D
{
    ParticleFieldShape2D shape = ParticleFieldShape2D::eUniform;
    glm::vec2 start { 0.0f };
    glm::vec2 end { 0.0f };
    glm::vec2 vector { 0.0f };
    float radius = 1.0f;
    float radialStrength = 0.0f;
    glm::vec2 depthResponse { 1.0f };
};

struct Particle2D
{
    ParticleEmitterId2D emitter = 0;
    glm::vec2 position { 0.0f };
    glm::vec2 velocity { 0.0f };
    glm::vec2 acceleration { 0.0f };
    glm::vec4 startColour { 1.0f };
    glm::vec4 endColour { 1.0f };
    float age = 0.0f;
    float lifetime = 1.0f;
    float initialDiameter = 4.0f;
    float endSizeScale = 1.0f;
    float rotation = 0.0f;
    float angularVelocity = 0.0f;
    float depth = 1.0f;
    float drag = 0.0f;

    float progress() const { return glm::clamp(age / lifetime, 0.0f, 1.0f); }
    float diameter() const { return initialDiameter * glm::mix(1.0f, endSizeScale, progress()); }
    glm::vec4 colour() const { return glm::mix(startColour, endColour, progress()); }
};

struct ParticleSystemOptions2D
{
    std::size_t capacity = 256;
    double stepSeconds = 1.0 / 120.0;
    unsigned maximumSubsteps = 8;
    std::uint32_t seed = 0;
};

class VIBRANCE_ENGINE_API ParticleSystem2D
{
public:
    explicit ParticleSystem2D(ParticleSystemOptions2D options = {});
    ParticleSystem2D(const ParticleSystem2D&) = delete;
    ParticleSystem2D& operator=(const ParticleSystem2D&) = delete;

    ParticleEmitterId2D add_emitter(const ParticleEmitter2D& emitter);
    bool configure_emitter(ParticleEmitterId2D id, const ParticleEmitter2D& emitter);
    bool remove_emitter(ParticleEmitterId2D id);
    void set_bounds(const ParticleBounds2D& bounds);
    void set_paused(bool paused);
    void reset();

    std::size_t burst(ParticleEmitterId2D id, std::size_t count, const ParticleRegion2D* region = nullptr);
    void apply_impulse(const ParticleField2D& field);
    unsigned advance(double elapsedSeconds, std::span<const ParticleField2D> fields = {});
    void transform_positions(glm::vec2 scale, glm::vec2 offset = glm::vec2(0.0f));

    std::span<const Particle2D> particles() const { return particles_; }
    std::size_t capacity() const { return options_.capacity; }

private:
    struct Emitter
    {
        ParticleEmitterId2D id;
        ParticleEmitter2D settings;
        double remainder = 0.0;
    };

    Emitter* find_emitter(ParticleEmitterId2D id);
    std::size_t emit(const Emitter& emitter, std::size_t count, const ParticleRegion2D& region);
    void step(std::span<const ParticleField2D> fields);
    float sample();

    ParticleSystemOptions2D options_;
    ParticleBounds2D bounds_;
    ParticleEmitterId2D nextId_ = 1;
    std::mt19937 random_;
    std::vector<Emitter> emitters_;
    std::vector<Particle2D> particles_;
    double elapsed_ = 0.0;
    bool paused_ = false;
};
}
