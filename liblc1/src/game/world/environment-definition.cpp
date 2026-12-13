#include "lc1/game/continent/village.hpp"
#include "lc1/game/world/environment.hpp"
#include "lc1/scene/lights/sphere-light.hpp"
#include "presentation-yaml.hpp"
#include <algorithm>
#include <cmath>

namespace lc1 {
namespace {
enum class Anchor { World, Spawn, Hearth, Chimney, Tower, Listener };

struct Sound {
    std::string clip;
    Anchor anchor;
    glm::vec3 offset;
    float gain;
    float reference_distance;
};

struct Zone {
    std::array<float, 2> center;
    float inner_radius;
    float outer_radius;
    Daylight daylight;
    std::vector<Sound> sounds;
};

struct Sphere {
    Anchor anchor;
    glm::vec3 offset;
    glm::vec3 color;
    float intensity;
    float radius;
    std::uint32_t shadow_samples;
};

struct Effect {
    StationaryEffect effect;
    Anchor anchor;
    glm::vec3 offset;
};

struct Map {
    std::vector<std::string> continents;

    struct Defaults {
        double initial_hour;
        float time_rate;
        Daylight daylight;
        EnvironmentDefinition::Sky sky;
        FogSettings fog;
    } environment;

    std::vector<Zone> zones;
    std::vector<Sphere> sphere_lights;
    std::vector<Effect> effects;
};
} // namespace

EnvironmentDefinition EnvironmentDefinition::load(std::filesystem::path const &path,
                                                  Continent const &continent)
{
    auto const maps = read_presentation_yaml<std::vector<Map>>(path);
    auto const &id = continent.identity().id;
    Map const *found = nullptr;
    for (auto const &map : maps) {
        if (!std::ranges::contains(map.continents, id))
            continue;
        if (found)
            throw Error("{}: multiple environments for continent {}", path.string(), id);
        found = &map;
    }
    if (!found)
        throw Error("{}: no environment for continent {}", path.string(), id);
    auto const &base = found->environment;
    if (!(base.initial_hour >= 0 && base.initial_hour < 24 && base.time_rate >= 0.01F &&
          base.time_rate <= 100 && base.fog.start >= 0 && base.fog.end > base.fog.start &&
          std::isfinite(base.fog.end)))
        throw Error("{}: invalid clock or fog range for {}", path.string(), id);
    EnvironmentDefinition result{
        base.initial_hour, base.time_rate, base.daylight, base.sky, base.fog, {}, {}, {}, {}};
    auto const origin = [&](Anchor anchor) -> glm::vec3 {
        switch (anchor) {
        case Anchor::World:
            return {};
        case Anchor::Spawn:
            return continent.spawn();
        case Anchor::Hearth:
        case Anchor::Chimney:
            if (continent.location(village::smithy))
                return anchor == Anchor::Hearth ? village::hearth : village::chimney;
            break;
        case Anchor::Tower:
            if (auto const *tower = continent.location(village::tower)) {
                auto const center = (tower->bounds.min + tower->bounds.max) * 0.5F;
                return {center.x, 0, center.y};
            }
            break;
        case Anchor::Listener:
            break;
        }
        throw Error("{}: invalid or unavailable anchor {} for {}", path.string(),
                    static_cast<int>(anchor), id);
    };
    for (auto const &zone : found->zones) {
        if (!(zone.inner_radius >= 0 && zone.outer_radius > zone.inner_radius &&
              std::isfinite(zone.outer_radius)))
            throw Error("{}: invalid zone radii for {}", path.string(), id);
        auto const index = result.zones.size();
        result.zones.push_back({{zone.center[0], zone.center[1]},
                                zone.inner_radius,
                                zone.outer_radius,
                                zone.daylight});
        for (auto const &sound : zone.sounds) {
            if (sound.clip.empty() ||
                !(sound.reference_distance > 0 && sound.gain >= 0 &&
                  std::isfinite(sound.reference_distance) && std::isfinite(sound.gain)))
                throw Error("{}: invalid sound emitter {}", path.string(), sound.clip);
            bool const follow = sound.anchor == Anchor::Listener;
            result.sounds.push_back({sound.clip,
                                     follow ? sound.offset : origin(sound.anchor) + sound.offset,
                                     follow, sound.gain, sound.reference_distance, index});
        }
    }
    for (auto const &light : found->sphere_lights)
        result.lights.push_back(to_light(
            scene::SphereLight{.base = {.color = light.color, .intensity = light.intensity},
                               .position = origin(light.anchor) + light.offset,
                               .radius = light.radius,
                               .shadow_sample_count = light.shadow_samples}));
    for (auto const &effect : found->effects)
        result.effects.push_back({effect.effect, origin(effect.anchor) + effect.offset});
    return result;
}
} // namespace lc1
