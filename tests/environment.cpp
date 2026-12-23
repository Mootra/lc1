#include "cases.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/world/particle-system.hpp"
#include "lc1/game/world/soundscape.hpp"

namespace tests {
lc1::EnvironmentDefinition load_environment(std::filesystem::path const &path)
{
    lc1::Continent const plain{{
        .origin = {0, 0},
        .tile_size = 16,
        .tiles = {{lc1::TileData{}}},
        .spawn = {1, 0, 1},
        .patches = {},
        .blocks = {},
        .locations = {},
        .roads = {},
    }};
    return lc1::EnvironmentDefinition::load(path, plain);
}

void daylight_and_fog(std::filesystem::path const &path)
{
    auto const config = load_environment(path);
    lc1::Environment environment{config};
    lc1::scene::Scene scene;
    lc1::scene::SceneLight sun{};
    environment.update(12, 0, {3, 0, 5}, sun, scene);
    check(sun.enabled && sun.parameters.intensity == 2 &&
              scene.diffuse_gi()->sky_radiance == glm::vec3{0, 1, 0},
          "zone daylight and sky radiance at noon");
    check(scene.sky()->color == glm::vec3{0.5F, 0.25F, 0.125F} && scene.fog()->start == 4 &&
              scene.fog()->end == 20,
          "configured sky and fog work without village landmarks");
    check(config.lights.at(0).range == 15.F, "local light range is loaded in metres");
    check(config.lights.at(0).position == glm::vec3{2, 2, 4}, "light offset resolves from spawn");
    environment.update(12, 0, {5, 0, 5}, sun, scene);
    check(sun.parameters.intensity == 5,
          "midway between the two radii blends both daylight values");
    environment.update(12, 0, {7, 0, 5}, sun, scene);
    check(sun.parameters.intensity == 8, "outside the zone uses the base daylight");
}

void clock_and_overrides(std::filesystem::path const &path)
{
    lc1::Environment environment{load_environment(path)};
    lc1::scene::Scene scene;
    lc1::scene::SceneLight sun{};
    environment.fog_settings().enabled = false;
    environment.update(0, 720, {3, 0, 5}, sun, scene);
    check(scene.sky()->elapsed_seconds == 720 && sun.enabled && !scene.fog() &&
              sun.parameters.direction.y < 0 && sun.parameters.intensity == 0.055F &&
              scene.diffuse_gi()->sky_radiance == glm::vec3{0.008F, 0.012F, 0.022F} &&
              environment.torch_strength() == 1,
          "midnight supplies cool moonlight and lights wall torches");
    sun.enabled = true;
    environment.update(12, 1440, {3, 0, 5}, sun, scene);
    check(sun.enabled && environment.torch_strength() == 0 && scene.sky()->elapsed_seconds == 1440,
          "noon snapshot restores daylight");
    sun.enabled = false;
    environment.update(12, 1440, {3, 0, 5}, sun, scene);
    check(!sun.enabled && scene.diffuse_gi()->sky_radiance == glm::vec3{0},
          "light filter disables indirect sky light");
    lc1::Environment reloaded{load_environment(path)};
    check(reloaded.fog_settings().enabled, "session overrides do not change the definition");
}

void zone_sound(std::filesystem::path const &path)
{
    auto const config = load_environment(path);
    lc1::Soundscape sounds{config};
    sounds.update({5, 10, 5});
    check(!sounds.emitters().empty(), "configured zone creates a sound emitter");
    check(sounds.emitters().front().position == glm::vec3{5, 11, 5} &&
              sounds.emitters().front().gain == 0.4F,
          "listener position selects its own zone weight and offset");
}

void stationary_particles(std::filesystem::path const &path)
{
    auto const config = load_environment(path);
    lc1::scene::Scene scene;
    lc1::ParticleEffects effects{};
    effects.smoke = {.count = 1,
                     .cycles_per_second = 1,
                     .drift = {0, 1, 0},
                     .width = {1, 2},
                     .radiance = {1, 0, 1},
                     .opacity = 0.5F};
    lc1::ParticleSystem particles{effects};
    particles.begin_frame(0);
    particles.submit(scene, config.effects);
    auto const smoke = scene.particles();
    check(smoke.size() == 2 && smoke[1].position - smoke[0].position == glm::vec3{5, 0, 0} &&
              smoke[0].radiance == effects.smoke.radiance,
          "two placements share one effect with independent positions");
    particles.begin_frame(0);
    particles.submit(scene, {});
    check(scene.particles().empty(), "removing the emitters clears the last frame");
}
} // namespace tests

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::cerr << "usage: lc1_environment_tests <fixture> [--case NAME]\n";
        return EXIT_FAILURE;
    }
    return tests::run(tests::cases, argc - 1, argv + 1, std::filesystem::path{argv[1]});
}
