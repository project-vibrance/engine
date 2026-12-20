#include <vibranceUI/particles/particles2d.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace vibrance
{
namespace
{
bool finite(glm::vec2 value)
{
    return std::isfinite(value.x) && std::isfinite(value.y);
}

bool finite(glm::vec4 value)
{
    return finite(glm::vec2(value.x, value.y)) && finite(glm::vec2(value.z, value.w));
}

bool valid(const ParticleRange<float>& range)
{
    return std::isfinite(range.minimum) && std::isfinite(range.maximum) && range.minimum <= range.maximum;
}

void validate(const ParticleRegion2D& region)
{
    if (!finite(region.centre) || !finite(region.halfExtent) || glm::any(glm::lessThan(region.halfExtent, glm::vec2(0.0f))))
        throw std::invalid_argument("Invalid particle spawn region.");
}

void validate(const ParticleEmitter2D& emitter)
{
    validate(emitter.region);
    if (!valid(emitter.lifetime) || emitter.lifetime.minimum <= 0.0f ||
        !valid(emitter.diameter) || emitter.diameter.minimum < 0.0f ||
        !valid(emitter.rotation) || !valid(emitter.angularVelocity) ||
        !valid(emitter.depth) || emitter.depth.minimum < 0.0f || emitter.depth.maximum > 1.0f ||
        !finite(emitter.velocity.minimum) || !finite(emitter.velocity.maximum) ||
        glm::any(glm::greaterThan(emitter.velocity.minimum, emitter.velocity.maximum)) ||
        !finite(emitter.acceleration) || !finite(emitter.startColour) || !finite(emitter.endColour) ||
        !std::isfinite(emitter.drag) || emitter.drag < 0.0f ||
        !std::isfinite(emitter.particlesPerSecond) || emitter.particlesPerSecond < 0.0f ||
        !std::isfinite(emitter.endSizeScale) || emitter.endSizeScale < 0.0f)
        throw std::invalid_argument("Invalid particle emitter settings.");
}

void validate(const ParticleField2D& field)
{
    if (!finite(field.start) || !finite(field.end) || !finite(field.vector) || !finite(field.depthResponse) ||
        !std::isfinite(field.radialStrength) ||
        (field.shape != ParticleFieldShape2D::eUniform && (!std::isfinite(field.radius) || field.radius <= 0.0f)))
        throw std::invalid_argument("Invalid particle force field.");
}

glm::vec2 field_vector(const ParticleField2D& field, const Particle2D& particle)
{
    const float response = glm::mix(field.depthResponse.x, field.depthResponse.y, particle.depth);
    if (field.shape == ParticleFieldShape2D::eUniform) return field.vector * response;

    glm::vec2 distance = particle.position - field.start;
    if (field.shape == ParticleFieldShape2D::eSegment)
    {
        const auto axis = field.end - field.start;
        const float lengthSquared = glm::dot(axis, axis);
        if (lengthSquared > 0.0f)
            distance -= axis * std::clamp(glm::dot(distance, axis) / lengthSquared, 0.0f, 1.0f);
    }
    const float distanceSquared = glm::dot(distance, distance);
    const float radiusSquared = field.radius * field.radius;
    if (!(distanceSquared < radiusSquared)) return glm::vec2(0.0f);
    const float falloff = 1.0f - distanceSquared / radiusSquared;
    auto vector = field.vector;
    if (field.radialStrength != 0.0f && distanceSquared > 0.0f)
        vector += distance * (field.radialStrength / std::sqrt(distanceSquared));
    return vector * (response * falloff * falloff);
}

bool constrain(float& position, float& velocity, float minimum, float maximum, ParticleBoundary2D boundary)
{
    if (!std::isfinite(position)) return false;
    if (boundary == ParticleBoundary2D::eNone || (position >= minimum && position <= maximum)) return true;
    if (boundary == ParticleBoundary2D::eKill) return false;

    const double extent = static_cast<double>(maximum) - minimum;
    const double period = boundary == ParticleBoundary2D::eBounce ? extent * 2.0 : extent;
    double positionInPeriod = std::fmod(static_cast<double>(position) - minimum, period);
    if (positionInPeriod < 0.0) positionInPeriod += period;
    const bool reflected = positionInPeriod >= extent;
    position = static_cast<float>(minimum + (reflected ? period - positionInPeriod : positionInPeriod));
    if (reflected) velocity = -velocity;
    return true;
}
}

ParticleSystem2D::ParticleSystem2D(ParticleSystemOptions2D options)
    : options_(options), random_(options.seed)
{
    if (!std::isfinite(options_.stepSeconds) || options_.stepSeconds <= 0.0 ||
        options_.stepSeconds > std::numeric_limits<float>::max() || options_.maximumSubsteps == 0)
        throw std::invalid_argument("Invalid particle simulation timestep.");
    particles_.reserve(options_.capacity);
}

ParticleEmitterId2D ParticleSystem2D::add_emitter(const ParticleEmitter2D& emitter)
{
    validate(emitter);
    if (nextId_ == 0) throw std::overflow_error("Particle emitter IDs exhausted.");
    emitters_.push_back({ nextId_, emitter });
    return nextId_++;
}

bool ParticleSystem2D::configure_emitter(ParticleEmitterId2D id, const ParticleEmitter2D& emitter)
{
    auto* existing = find_emitter(id);
    if (!existing) return false;
    validate(emitter);
    existing->settings = emitter;
    existing->remainder = 0.0;
    return true;
}

bool ParticleSystem2D::remove_emitter(ParticleEmitterId2D id)
{
    return std::erase_if(emitters_, [id](const Emitter& emitter) { return emitter.id == id; }) != 0;
}

void ParticleSystem2D::set_bounds(const ParticleBounds2D& bounds)
{
    if (!finite(bounds.minimum) || !finite(bounds.maximum) ||
        (bounds.horizontal != ParticleBoundary2D::eNone && bounds.minimum.x >= bounds.maximum.x) ||
        (bounds.vertical != ParticleBoundary2D::eNone && bounds.minimum.y >= bounds.maximum.y))
        throw std::invalid_argument("Invalid particle bounds.");
    bounds_ = bounds;
}

void ParticleSystem2D::set_paused(bool paused)
{
    paused_ = paused;
}

void ParticleSystem2D::reset()
{
    particles_.clear();
    elapsed_ = 0.0;
    for (auto& emitter : emitters_) emitter.remainder = 0.0;
    random_.seed(options_.seed);
}

std::size_t ParticleSystem2D::burst(ParticleEmitterId2D id, std::size_t count, const ParticleRegion2D* region)
{
    const auto* emitter = find_emitter(id);
    if (!emitter) return 0;
    if (region) validate(*region);
    return emit(*emitter, count, region ? *region : emitter->settings.region);
}

void ParticleSystem2D::apply_impulse(const ParticleField2D& field)
{
    if (paused_) return;
    validate(field);
    for (auto& particle : particles_)
    {
        const auto velocity = particle.velocity + field_vector(field, particle);
        if (finite(velocity)) particle.velocity = velocity;
    }
}

unsigned ParticleSystem2D::advance(double elapsedSeconds, std::span<const ParticleField2D> fields)
{
    if (paused_ || !std::isfinite(elapsedSeconds) || elapsedSeconds <= 0.0) return 0;
    for (const auto& field : fields) validate(field);
    const double interval = options_.stepSeconds;
    elapsed_ = std::min(elapsed_ + elapsedSeconds, interval * options_.maximumSubsteps);
    unsigned steps = 0;
    while (steps < options_.maximumSubsteps && elapsed_ + interval * 1e-9 >= interval)
    {
        step(fields);
        elapsed_ = std::max(0.0, elapsed_ - interval);
        ++steps;
    }
    return steps;
}

void ParticleSystem2D::transform_positions(glm::vec2 scale, glm::vec2 offset)
{
    if (!finite(scale) || !finite(offset)) throw std::invalid_argument("Invalid particle transform.");
    for (auto& particle : particles_) particle.position = particle.position * scale + offset;
}

ParticleSystem2D::Emitter* ParticleSystem2D::find_emitter(ParticleEmitterId2D id)
{
    const auto found = std::ranges::find(emitters_, id, &Emitter::id);
    return found == emitters_.end() ? nullptr : &*found;
}

std::size_t ParticleSystem2D::emit(const Emitter& emitter, std::size_t count, const ParticleRegion2D& region)
{
    const auto& settings = emitter.settings;
    const auto emitted = std::min(count, options_.capacity - particles_.size());
    const auto scalar = [this](const ParticleRange<float>& range) {
        return std::lerp(range.minimum, range.maximum, sample());
    };
    for (std::size_t index = 0; index < emitted; ++index)
    {
        glm::vec2 position = region.centre;
        if (region.shape == ParticleSpawnShape2D::eBox)
            position += (glm::vec2 { sample(), sample() } * 2.0f - 1.0f) * region.halfExtent;
        else if (region.shape == ParticleSpawnShape2D::eDisc)
        {
            const float angle = sample() * 2.0f * std::numbers::pi_v<float>;
            const float radius = std::sqrt(sample());
            position += glm::vec2 { std::cos(angle), std::sin(angle) } * radius * region.halfExtent;
        }

        particles_.push_back(Particle2D {
            .emitter = emitter.id,
            .position = position,
            .velocity = {
                std::lerp(settings.velocity.minimum.x, settings.velocity.maximum.x, sample()),
                std::lerp(settings.velocity.minimum.y, settings.velocity.maximum.y, sample())
            },
            .acceleration = settings.acceleration,
            .startColour = settings.startColour,
            .endColour = settings.endColour,
            .lifetime = scalar(settings.lifetime),
            .initialDiameter = scalar(settings.diameter),
            .endSizeScale = settings.endSizeScale,
            .rotation = scalar(settings.rotation),
            .angularVelocity = scalar(settings.angularVelocity),
            .depth = scalar(settings.depth),
            .drag = settings.drag
        });
    }
    return emitted;
}

void ParticleSystem2D::step(std::span<const ParticleField2D> fields)
{
    const auto seconds = static_cast<float>(options_.stepSeconds);
    for (auto& particle : particles_)
    {
        particle.age += seconds;
        if (particle.age >= particle.lifetime) continue;

        auto acceleration = particle.acceleration;
        for (const auto& field : fields) acceleration += field_vector(field, particle);
        particle.velocity = (particle.velocity + acceleration * seconds) / (1.0f + particle.drag * seconds);
        particle.position += particle.velocity * seconds;
        particle.rotation += particle.angularVelocity * seconds;
        if (!std::isfinite(particle.rotation) ||
            !constrain(particle.position.x, particle.velocity.x, bounds_.minimum.x, bounds_.maximum.x, bounds_.horizontal) ||
            !constrain(particle.position.y, particle.velocity.y, bounds_.minimum.y, bounds_.maximum.y, bounds_.vertical))
            particle.age = particle.lifetime;
    }
    std::erase_if(particles_, [](const Particle2D& particle) { return particle.age >= particle.lifetime; });

    for (auto& emitter : emitters_)
    {
        if (!emitter.settings.emitting || emitter.settings.particlesPerSecond == 0.0f) continue;
        double count = 0.0;
        emitter.remainder = std::modf(emitter.remainder + emitter.settings.particlesPerSecond * options_.stepSeconds, &count);
        const auto available = options_.capacity - particles_.size();
        emit(emitter, count >= static_cast<double>(available) ? available : static_cast<std::size_t>(count),
            emitter.settings.region);
    }
}

float ParticleSystem2D::sample()
{
    return static_cast<float>(random_() >> 8u) * (1.0f / 16777216.0f);
}
}
