#pragma once
#include "lc1/game/world/environment.hpp"
#include "lc1/scene/scene.hpp"
#include <array>
#include <span>

namespace lc1 {
struct ParticleEffects {
    using Range = std::array<float, 2>;

    struct Torch {
        glm::vec3 tip;
        float emission_rate;
        float radius;
        Range lifetime;
        Range speed;
        float acceleration;
        Range width;
        glm::vec3 start_color;
        glm::vec3 end_color;
        float opacity;
        float spark_probability;
        Range spark_lifetime;
        Range spark_speed;
        float spark_acceleration;
        glm::vec3 spark_color;

        struct Light {
            glm::vec3 color;
            float intensity;
            float radius;
            float height;
        } light;
    } torch;

    struct Furnace {
        float emission_rate;
        std::array<float, 2> radii;
        Range lifetime;
        Range speed;
        float acceleration;
        Range width;
        glm::vec3 start_color;
        glm::vec3 end_color;
        float opacity;
    } furnace;

    struct Smoke {
        unsigned count;
        float cycles_per_second;
        glm::vec3 drift;
        Range width;
        glm::vec3 radiance;
        float opacity;
    } smoke;

    static ParticleEffects load(std::filesystem::path const &path);
};

struct TorchEmitter {
    struct FlameParticle {
        glm::vec3 position;
        glm::vec3 velocity;
        float age;
        float lifetime;
        float variation;
        bool spark;
    };

    std::vector<FlameParticle> particles;
    glm::vec3 previous_tip{};
    float emission = 0;
    std::uint32_t particle_sequence = 0;
    bool burning = false;
};

class ParticleSystem {
  public:
    explicit ParticleSystem(ParticleEffects effects) : effects_(effects) {}

    void begin_frame(float delta_seconds);
    void mist(std::span<glm::vec3 const> impacts, glm::vec3 observer);
    void spring(glm::vec3 position);
    void rapids(std::span<glm::vec3 const> points, glm::vec3 observer);
    void precipitation(glm::vec3 position, Continent const &continent, bool snow);
    scene::Light emit_torch(TorchEmitter &emitter, std::uint32_t keyid, glm::mat4 const &transform,
                            float density = 1.F);
    void submit(scene::Scene &scene, std::span<EffectPlacement const> placements);

  private:
    ParticleEffects effects_;
    float flame_time_ = 0;
    float delta_seconds_ = 0;
    std::vector<scene::Particle> visible_;
};
} // namespace lc1
