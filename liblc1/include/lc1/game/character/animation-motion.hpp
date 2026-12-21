#pragma once

#include "lc1/game/character/character-animation.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace lc1 {

struct ModelConfig;

struct TimedCharacterAnimation {
    CharacterAnimation clip = CharacterAnimation::Idle;
    float seconds = 0;
};

struct AnimationMotionClip {
    std::string name;
    float duration = 0;
    float speed_from = 0;
    float speed_to = 0;
    CharacterAnimation next = CharacterAnimation::Idle;
    float next_phase = 0;
    float turn = 0;
};

struct AnimationMotion {
    std::array<AnimationMotionClip, character_animation_count> clips{};
    float attack_start;
    float attack_end;

    AnimationMotionClip const &operator[](CharacterAnimation action) const
    {
        return clips[static_cast<std::size_t>(action)];
    }
};

// One cache per world load. Characters copy resolved values and own their playback clocks.
class AnimationMetadata {
  public:
    explicit AnimationMetadata(std::filesystem::path const &root) : root_(root) {}

    void clear()
    {
        durations_.clear();
        profiles_.clear();
    }

    float duration(ModelConfig const &config, std::string const &name);
    std::optional<AnimationMotion> motion(ModelConfig const &config);

  private:
    std::optional<AnimationMotion> read_motion(ModelConfig const &config);
    std::filesystem::path root_;
    std::map<std::string, std::map<std::string, float>> durations_;
    using ProfileKey = std::pair<std::string, std::map<std::string, std::string>>;
    std::map<ProfileKey, std::optional<AnimationMotion>> profiles_;
};

} // namespace lc1
