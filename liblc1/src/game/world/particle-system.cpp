#include "lc1/game/world/particle-system.hpp"
#include "lc1/scene/lights/sphere-light.hpp"
#include "presentation-yaml.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <limits>

namespace lc1 {
namespace {
// Independent uniform samples keep position, speed and lifetime uncorrelated.
glm::vec4 samples(std::uint32_t sequence, std::uint32_t seed)
{
    glm::vec4 result;
    for (int axis = 0; axis < 4; ++axis) {
        auto hash = sequence * 747796405U + seed * 2891336453U +
                    static_cast<std::uint32_t>(axis) * 277803737U;
        hash = ((hash >> ((hash >> 28U) + 4U)) ^ hash) * 277803737U;
        hash = (hash >> 22U) ^ hash;
        result[axis] = static_cast<float>(hash & 0xffffffU) / 16777216.0F;
    }
    return result;
}

float sample_range(ParticleEffects::Range const &range, float fraction)
{
    return range[0] + fraction * (range[1] - range[0]);
}
} // namespace

ParticleEffects ParticleEffects::load(std::filesystem::path const &path)
{
    auto effects = read_presentation_yaml<ParticleEffects>(path);
    auto const &torch = effects.torch;
    auto const &furnace = effects.furnace;
    auto const valid_range = [](Range const &range) {
        return range[0] > 0 && range[1] >= range[0] && std::isfinite(range[1]);
    };
    if (!valid_range(torch.lifetime) || !valid_range(torch.spark_lifetime) ||
        !valid_range(furnace.lifetime) || !valid_range(torch.width) ||
        !valid_range(furnace.width) || !valid_range(effects.smoke.width) ||
        !(torch.spark_probability >= 0 && torch.spark_probability <= 1) ||
        !(torch.emission_rate > 0 &&
          static_cast<double>(torch.emission_rate) *
                  std::max({1.F, torch.lifetime[1], torch.spark_lifetime[1]}) <
              std::numeric_limits<unsigned>::max()) ||
        !(furnace.emission_rate > 0 &&
          static_cast<double>(furnace.emission_rate) * furnace.lifetime[1] <
              std::numeric_limits<unsigned>::max()))
        throw Error("{}: invalid particle lifetime, width, probability or emission rate",
                    path.string());
    return effects;
}

void ParticleSystem::begin_frame(float delta_seconds)
{
    flame_time_ += delta_seconds;
    delta_seconds_ = delta_seconds;
    visible_.clear();
}

scene::Light ParticleSystem::emit_torch(TorchEmitter &emitter, std::uint32_t keyid,
                                        glm::mat4 const &transform)
{
    auto const &def = effects_.torch;
    auto const emission_rate = def.emission_rate;
    auto const delta_seconds = delta_seconds_;
    auto const tip = glm::vec3{transform * glm::vec4{def.tip, 1}};
    if (!emitter.burning) {
        emitter.previous_tip = tip;
        emitter.emission = 0;
    }
    for (auto &particle : emitter.particles) {
        auto const acceleration =
            glm::vec3{0, particle.spark ? def.spark_acceleration : def.acceleration, 0};
        particle.age += delta_seconds;
        particle.position += particle.velocity * delta_seconds +
                             acceleration * (0.5F * delta_seconds * delta_seconds);
        particle.velocity += acceleration * delta_seconds;
    }
    std::erase_if(emitter.particles,
                  [](auto const &particle) { return particle.age >= particle.lifetime; });
    // Spawn only births still relevant after a long frame, rather than a stale backlog.
    auto const interval =
        std::min(delta_seconds, std::max(1.F, std::max(def.lifetime[1], def.spark_lifetime[1])));
    emitter.emission += interval * emission_rate;
    auto const count = static_cast<unsigned>(emitter.emission);
    emitter.emission -= static_cast<float>(count);
    for (unsigned birth = 0; birth < count; ++birth) {
        auto const sequence = ++emitter.particle_sequence;
        auto const random = samples(sequence, keyid);
        float const variation = random.z;
        float const angle = random.x * glm::two_pi<float>();
        bool const spark = random.w < def.spark_probability;
        float const lifetime = spark ? sample_range(def.spark_lifetime, variation)
                                     : sample_range(def.lifetime, random.w);
        float const age =
            (static_cast<float>(count - 1 - birth) + emitter.emission) / emission_rate;
        if (age >= lifetime)
            continue;
        float const radius = std::sqrt(random.y) * def.radius;
        auto const offset = glm::vec3{std::cos(angle) * radius, 0, std::sin(angle) * radius};
        // The broad birth disk converges toward the plume axis as particles rise.
        auto const velocity =
            spark ? glm::vec3{std::cos(angle) * 0.25F, sample_range(def.spark_speed, variation),
                              std::sin(angle) * 0.25F}
                  : -offset / lifetime + glm::vec3{0, sample_range(def.speed, variation), 0};
        auto const fraction = delta_seconds > 0 ? age / delta_seconds : 0;
        auto const origin = glm::mix(tip, emitter.previous_tip, fraction) + offset;
        auto const acceleration =
            glm::vec3{0, spark ? def.spark_acceleration : def.acceleration, 0};
        emitter.particles.push_back({origin + velocity * age + acceleration * (0.5F * age * age),
                                     velocity + acceleration * age, age, lifetime, variation,
                                     spark});
    }
    emitter.previous_tip = tip;
    emitter.burning = true;
    for (auto const &particle : emitter.particles) {
        float const life = particle.age / particle.lifetime;
        float const fade = glm::smoothstep(0.0F, 0.0025F, particle.age) * (1 - life) * (1 - life);
        auto const width = particle.spark
                               ? 0.012F
                               : sample_range(def.width, particle.variation) * (1 - life * 0.65F);
        visible_.push_back({
            .position = particle.position +
                        (particle.spark
                             ? glm::vec3{0}
                             : glm::vec3{std::sin(particle.age * 17 + particle.variation * 23), 0,
                                         std::cos(particle.age * 13 + particle.variation * 31)} *
                                   (0.035F * life * (1 - life))),
            .size = {width, particle.spark ? 0.04F : width},
            .radiance =
                particle.spark ? def.spark_color : glm::mix(def.start_color, def.end_color, life),
            .opacity = particle.spark ? fade : fade * def.opacity,
            .rotation = particle.spark ? particle.variation * 3
                                       : std::sin(flame_time_ * 5 + particle.variation * 8) * 0.16F,
            .spark = particle.spark,
        });
    }
    auto const phase = flame_time_ + static_cast<float>(keyid) * 1.73F;
    auto const flicker = std::sin(phase * 9.1F) * 0.07F + std::sin(phase * 15.7F) * 0.04F;

    return to_light(scene::SphereLight{
        .base = {.color = def.light.color, .intensity = def.light.intensity * (1 + flicker)},
        .position = tip + glm::vec3{0, def.light.height, 0},
        .radius = def.light.radius,
        .shadow_sample_count = 2});
}

void ParticleSystem::submit(scene::Scene &scene, std::span<EffectPlacement const> placements)
{
    for (auto const &placement : placements) {
        if (placement.effect == StationaryEffect::Furnace) {
            auto const &def = effects_.furnace;
            // Reconstruct live births on a fixed clock; each birth gets independent variation.
            auto const furnace_rate = def.emission_rate;
            auto const clock = flame_time_ * furnace_rate;
            auto const latest = static_cast<std::uint32_t>(std::floor(clock));
            auto const births =
                static_cast<std::uint32_t>(std::ceil(def.lifetime[1] * furnace_rate));
            for (std::uint32_t i = 0; i < births; ++i) {
                auto const random = samples(latest - i, 0xfaceU);
                float const age = (static_cast<float>(i) + glm::fract(clock)) / furnace_rate;
                float const lifetime = sample_range(def.lifetime, random.w);
                if (age >= lifetime)
                    continue;
                float const life = age / lifetime;
                float const angle = random.x * glm::two_pi<float>();
                float const radius = std::sqrt(random.y) * (1 - life);
                float const sway = std::sin(age * 12 + random.z * 23) * life * (1 - life);
                float const width = sample_range(def.width, random.z) * (1 - life * 0.7F);
                visible_.push_back({
                    .position = placement.position +
                                glm::vec3{std::cos(angle) * radius * def.radii[0] + sway * 0.15F,
                                          age * sample_range(def.speed, random.z) +
                                              0.5F * def.acceleration * age * age,
                                          std::sin(angle) * radius * def.radii[1] + sway * 0.12F},
                    .size = {width, width},
                    .radiance = glm::mix(def.start_color, def.end_color, life),
                    .opacity =
                        glm::smoothstep(0.0F, 0.025F, age) * (1 - life) * (1 - life) * def.opacity,
                    .spark = false,
                });
            }
        }
        else {
            auto const &def = effects_.smoke;
            // Sparse smoke shares the sorted transparent pass, with no emissive light.
            for (unsigned i = 0; i < def.count; ++i) {
                float const phase =
                    glm::fract(flame_time_ * def.cycles_per_second +
                               static_cast<float>(i) / static_cast<float>(def.count));
                float const width = sample_range(def.width, phase);
                visible_.push_back({
                    .position = placement.position + glm::vec3{phase * def.drift.x,
                                                               0.3F + phase * def.drift.y,
                                                               std::sin(phase * 5) * def.drift.z},
                    .size = {width, width * 1.4F},
                    .radiance = def.radiance,
                    .opacity = def.opacity * (1 - phase) * (1 - phase),
                    .rotation = phase * 0.3F,
                    .spark = false,
                });
            }
        }
    }
    scene.set_particles(std::move(visible_));
}
} // namespace lc1
