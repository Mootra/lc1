#pragma once

#include "lc1/scene/lights/light.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace lc1 {
class Continent;

namespace scene {
class Scene;
struct SceneLight;
} // namespace scene

struct FogSettings {
    bool enabled;
    float start;
    float end;
    glm::vec3 radiance;
};

struct Daylight {
    glm::vec3 color;
    float intensity;
    glm::vec3 sky_radiance;
};

struct EnvironmentZone {
    glm::vec2 center;
    float inner_radius;
    float outer_radius;
    Daylight daylight;

    float weight(glm::vec3 position) const;
};

struct SoundEmitterDefinition {
    std::string clip;
    glm::vec3 position;
    bool follow_listener;
    float gain;
    float reference_distance;
    std::size_t zone;
};

enum class StationaryEffect { Furnace, Smoke };

struct EffectPlacement {
    StationaryEffect effect;
    glm::vec3 position;
};

struct EnvironmentDefinition {
    double initial_hour;
    float time_rate;
    Daylight daylight;

    struct Sky {
        glm::vec3 day;
        glm::vec3 twilight;
        glm::vec3 night;
    } sky;

    FogSettings fog;
    std::vector<EnvironmentZone> zones;
    std::vector<scene::Light> lights;
    std::vector<SoundEmitterDefinition> sounds;
    std::vector<EffectPlacement> effects;

    static EnvironmentDefinition load(std::filesystem::path const &path,
                                      Continent const &continent);
};

class Environment {
  public:
    explicit Environment(EnvironmentDefinition definition);

    EnvironmentDefinition const &definition() const { return definition_; }

    double time_of_day() const { return time_of_day_; }

    float time_rate() const { return time_rate_; }

    void set_time_rate(float rate) { time_rate_ = rate; }

    FogSettings &fog_settings() { return fog_; }

    // The caller applies the current light filter before each update.
    void update(float delta_seconds, glm::vec3 position, scene::SceneLight &sun,
                scene::Scene &scene);

  private:
    EnvironmentDefinition const definition_;
    double time_of_day_;
    double elapsed_seconds_ = 0;
    float time_rate_;
    FogSettings fog_;
};
} // namespace lc1
