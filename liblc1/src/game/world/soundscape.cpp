#include "lc1/game/world/soundscape.hpp"
#include "lc1/game/world/environment.hpp"

namespace lc1 {
Soundscape::Soundscape(EnvironmentDefinition const &environment) : environment_(&environment)
{
    for (auto const &sound : environment.sounds)
        emitters_.push_back({.clip = sound.clip,
                             .position = sound.position,
                             .reference_distance = sound.reference_distance});
}

void Soundscape::update(glm::vec3 listener_position)
{
    for (std::size_t i = 0; i < emitters_.size(); ++i) {
        auto const &sound = environment_->sounds[i];
        auto &emitter = emitters_[i];
        if (sound.follow_listener)
            emitter.position = listener_position + sound.position;
        emitter.gain = sound.gain * environment_->zones[sound.zone].weight(listener_position);
    }
}

std::span<SoundEmitter const> Soundscape::emitters() const
{
    return emitters_;
}
} // namespace lc1
