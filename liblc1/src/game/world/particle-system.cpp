#include "lc1/game/world/particle-system.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/terrain/terrain.hpp"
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

void ParticleSystem::rapids(std::span<glm::vec3 const> points, glm::vec3 observer)
{
    for (auto p : points) {
        if (glm::distance(p, observer) > 90.F)
            continue;
        auto const random =
            samples(static_cast<unsigned>(int(p.x * 8)), static_cast<unsigned>(int(p.z * 8)));
        float const t = glm::fract(flame_time_ * 2.4F + random.x);
        float const size = 0.11F + random.y * 0.23F;
        visible_.push_back(
            {.position = p + glm::vec3{(random.z - .5F) * t * .35F, 0.8F * t - 0.85F * t * t,
                                       (random.w - .5F) * t * .35F},
             .size = {size, size * 0.78F},
             .radiance = {0.55F, 0.81F, 0.9F},
             .opacity = 0.7F * (1 - t)});
    }
}

void ParticleSystem::mist(std::span<glm::vec3 const> impacts, glm::vec3 observer)
{
    for (auto p : impacts) {
        if (glm::distance(p, observer) > 100.F)
            continue;
        for (unsigned i = 0; i < 3; ++i) {
            auto const seed = samples(static_cast<unsigned>(int(p.x * 8)) + i,
                                      static_cast<unsigned>(int(p.z * 8)));
            float const t = glm::fract(flame_time_ * (.37F + .17F * seed.x) + seed.y);
            // A short ballistic splash travels through the longer-lived mist.
            float const phase = glm::fract(flame_time_ * (1.7F + seed.z) + seed.w);
            float const angle = seed.y * glm::two_pi<float>();
            float const radius = phase * (.25F + .65F * seed.x);
            float const height = 4.F * phase * (1.F - phase) * (.22F + .48F * seed.w);
            float const drop = .065F + .085F * seed.z;
            visible_.push_back({.position = p + glm::vec3{radius * std::cos(angle), height,
                                                          radius * std::sin(angle)},
                                .size = {drop, drop * (1.F + std::abs(2.F * phase - 1.F))},
                                .radiance = {.58F, .76F, .81F},
                                .opacity = .52F * (1 - phase),
                                .mist = true});
            float const width = .6F + t * (1.4F + seed.z);
            auto const wind = glm::vec3{.6F + seed.w, .85F + seed.z, seed.x - .5F};
            visible_.push_back({.position = p + t * wind,
                                .size = {width, width * .82F},
                                .radiance = {.4F, .57F, .61F},
                                .opacity = .08F * glm::sin(t * glm::pi<float>()),
                                .rotation = seed.x + t,
                                .mist = true});
        }
    }
}

void ParticleSystem::spring(glm::vec3 position)
{
    for (unsigned i = 0; i < 70; ++i) {
        auto const random = samples(i, 417);
        float const phase = glm::fract(random.x + flame_time_ * (1.2F + random.y));
        float const angle = random.z * glm::two_pi<float>();
        float const radius = (0.07F + phase * 0.45F) * random.w;
        float const rise = 4 * phase * (1 - phase) * (0.08F + random.y * 0.24F);
        float const size = 0.035F + random.w * 0.055F;
        visible_.push_back({.position = position + glm::vec3{radius * std::cos(angle), rise,
                                                             radius * std::sin(angle)},
                            .size = {size, size * 1.6F},
                            .radiance = {0.42F, 0.72F, 0.84F},
                            .opacity = 0.66F * (1 - phase)});
    }
}

void ParticleSystem::precipitation(glm::vec3 position, Continent const &continent, bool snow)
{
    // Stable world-space cells avoid moving the shower with the camera.
    float const fall = flame_time_ * (snow ? .09F : 1.F);
    auto const center = glm::ivec2(glm::floor(glm::vec2(position.x, position.z)));
    for (int x = center.x - 12; x <= center.x + 12; ++x)
        for (int z = center.y - 12; z <= center.y + 12; ++z) {
            auto const random = samples(static_cast<unsigned>(x) * 7919U + static_cast<unsigned>(z),
                                        continent.seed());
            glm::vec3 const p{x + random.x, position.y + 14.F * glm::fract(random.y - fall) - 2.F,
                              z + random.z};
            if (p.y < Terrain::relief(continent, {p.x, p.z}))
                continue;
            if (snow) {
                float const drift = .32F * std::sin(flame_time_ + random.z * glm::two_pi<float>());
                float const size = .04F + .05F * random.w;
                visible_.push_back({.position = p + glm::vec3{drift, 0, 0},
                                    .size = {size, size},
                                    .radiance = {.81F, .88F, 1.F},
                                    .opacity = .8F});
                continue;
            }
            visible_.push_back({.position = p,
                                .size = {0.022F, 0.34F},
                                .radiance = {0.42F, 0.53F, 0.62F},
                                .opacity = 0.34F,
                                .rotation = 0.12F});
        }
}

void ParticleSystem::begin_frame(float delta_seconds)
{
    flame_time_ += delta_seconds;
    delta_seconds_ = delta_seconds;
    visible_.clear();
}

scene::Light ParticleSystem::emit_torch(TorchEmitter &emitter, std::uint32_t keyid,
                                        glm::mat4 const &transform, float density)
{
    auto const &def = effects_.torch;
    auto const emission_rate = def.emission_rate * density;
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
