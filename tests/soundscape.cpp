#include "lc1/game/world/soundscape.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/world/audio-presentation.hpp"
#include "lc1/game/world/environment.hpp"
#include "support/runner.hpp"
#include <filesystem>
#include <vector>

namespace tests {
void audio_playback(std::filesystem::path const &assets)
{
    auto const continent = lc1::Continent::make_present();
    auto const environment =
        lc1::EnvironmentDefinition::load("runtime/client/presentation/maps.yaml", continent);
    // CTest selects OpenAL Soft's null backend; this never needs a speaker or GPU.
    for (int reload = 0; reload < 2; ++reload) {
        lc1::AudioPresentation presentation{environment, assets, 1.F};
        presentation.update({0, 2, 130}, {0, 0, -1}, {0, 1, 0});
        presentation.set_volume(0);
        presentation.update({1000, 2, 1000}, {1, 0, 0}, {0, 1, 0});
        presentation.set_volume(50);
        auto sound = lc1::audio::Sound::load_from_file(presentation.context(),
                                                       assets / "audio/village/wind.wav");
        lc1::audio::Source music{presentation.context()};
        music.play(sound);
        check(music.is_playing(), "shared context supports independent music playback");
        music.stop();
        check(!music.is_playing(), "independent music stops before context teardown");
    }
}

void soundscape()
{
    lc1::EnvironmentDefinition const plain{};
    lc1::Soundscape empty{plain};
    empty.update({0, 0, 0});
    check(empty.emitters().empty(), "an environment without sounds has no emitters");

    lc1::EnvironmentDefinition environment{};
    environment.zones.push_back(
        {.center = {2, 3}, .inner_radius = 1, .outer_radius = 5, .daylight = {}});
    environment.sounds = {
        {.clip = "wind",
         .position = {0, 0, 0},
         .follow_listener = true,
         .gain = 0.5F,
         .reference_distance = 1,
         .zone = 0},
        {.clip = "bell",
         .position = {4, 5, 6},
         .follow_listener = false,
         .gain = 1,
         .reference_distance = 2,
         .zone = 0},
    };
    lc1::Soundscape sounds{environment};
    glm::vec3 const listener{2, 2, 3};
    sounds.update(listener);
    auto const near =
        std::vector<lc1::SoundEmitter>{sounds.emitters().begin(), sounds.emitters().end()};
    check(near.size() == 2 && near[0].clip == "wind" && near[0].gain == 0.5F &&
              near[0].position == listener && near[1].clip == "bell" && near[1].gain == 1 &&
              near[1].position == glm::vec3{4, 5, 6},
          "inside the zone both the listener and the fixed source use their configured gain");
    glm::vec3 const far{9, 3, 3};
    sounds.update(far);
    check(sounds.emitters().size() == near.size(), "moving the listener preserves the emitters");
    for (std::size_t i = 0; i < near.size(); ++i) {
        auto const &emitter = sounds.emitters()[i];
        check(emitter.clip == near[i].clip, "moving the listener preserves emitter identity");
        check(emitter.gain == 0, "leaving the zone fades its ambience to silence");
        check(emitter.position == (emitter.clip == "wind" ? far : near[i].position),
              "localized emitters remain at their landmarks while wind follows the listener");
    }
    sounds.update(listener);
    for (std::size_t i = 0; i < near.size(); ++i)
        check(sounds.emitters()[i].gain == near[i].gain, "returning restores the ambient mix");
}

} // namespace tests

int main(int argc, char **argv)
{
    if (argc == 3 && std::string_view{argv[1]} == "--backend")
        return tests::run_case("audio_playback", [&] { tests::audio_playback(argv[2]); });
    if (argc != 1) {
        std::cerr << "usage: lc1_soundscape_tests [--backend asset-root]\n";
        return EXIT_FAILURE;
    }
    return tests::run_case("soundscape", tests::soundscape);
}
