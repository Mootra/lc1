#include "lc1/game/character/character.hpp"

#include "lc1/error.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/physics/world-collision.hpp"
#include "lc1/utf8-path.hpp"

#include <rfl/enums.hpp>
#include <rfl/yaml.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <spdlog/spdlog.h>

namespace lc1 {
namespace motion_config {

struct MotionClipConfig {
    std::string clip;
    rfl::DefaultVal<float> speed_from;
    rfl::DefaultVal<float> speed_to;
    rfl::DefaultVal<CharacterAnimation> next{CharacterAnimation::Idle};
    rfl::DefaultVal<float> next_phase;
    rfl::DefaultVal<float> turn;
};

struct MotionFile {
    rfl::DefaultVal<std::array<float, 2>> attack_window{
        {combat::windup / combat::swing_duration, combat::active_end / combat::swing_duration}};
    std::map<std::string, MotionClipConfig> actions;
};

} // namespace motion_config

namespace {
bool loops(CharacterAnimation clip)
{
    return clip == CharacterAnimation::Idle || clip == CharacterAnimation::Walk ||
           clip == CharacterAnimation::Sprint;
}

} // namespace

float AnimationMetadata::duration(ModelConfig const &config, std::string const &name)
{
    if (name.empty())
        return 0;
    if (!config.animations.value().empty()) {
        for (auto const &clip : config.animations.value())
            if (clip.name == name) {
                float duration = 0;
                for (auto const &channel : clip.channels)
                    if (!channel.times.empty())
                        duration = std::max(duration, channel.times.back());
                return duration;
            }
        throw Error("model is missing animation {}", name);
    }
    auto const &path = config.path.value();
    if (!config.nodes.value().empty() || path.empty() || path.starts_with("builtin:") ||
        path_from_utf8(path).extension() == ".obj")
        throw Error("model is missing animation {}", name);
    auto found = durations_.find(path);
    if (found == durations_.end()) {
        auto const started = std::chrono::steady_clock::now();
        auto const model = root_ / path_from_utf8(path);
        auto metadata = model;
        metadata += ".clips";
        std::map<std::string, float> clips;
        bool const offline =
            model.extension() == ".glb" && std::filesystem::exists(metadata) &&
            std::filesystem::last_write_time(metadata) >= std::filesystem::last_write_time(model);
        if (offline) {
            std::ifstream stream{metadata};
            std::string format;
            std::uintmax_t size;
            std::size_t count;
            if (!(stream >> format >> size >> count) || format != "LC1CLIPS1" ||
                size != std::filesystem::file_size(model))
                throw Error("invalid or stale animation metadata for {}", path);
            for (std::size_t i = 0; i < count; ++i) {
                std::string clip;
                float seconds;
                if (!(stream >> std::quoted(clip) >> seconds) || !std::isfinite(seconds) ||
                    seconds < 0 || !clips.emplace(std::move(clip), seconds).second)
                    throw Error("invalid animation metadata for {}", path);
            }
            if (!(stream >> std::ws).eof())
                throw Error("unexpected trailing animation metadata for {}", path);
        }
        else {
            clips = scene::ModelDefinition::load_animation_durations(model);
        }
        spdlog::debug(
            "[animation] metadata path={} offline={} elapsed_ms={}", path, offline,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count());
        found = durations_.emplace(path, std::move(clips)).first;
    }
    auto const clip = found->second.find(name);
    if (clip == found->second.end())
        throw Error("model is missing animation {}", name);
    return clip->second;
}

std::optional<AnimationMotion> AnimationMetadata::motion(ModelConfig const &config)
{
    // Inline hierarchies replace the file's clips and can differ even for identical paths.
    if (!config.nodes.value().empty())
        return read_motion(config);
    ProfileKey key{config.path.value(), config.animation_bindings.value()};
    if (auto found = profiles_.find(key); found != profiles_.end())
        return found->second;
    return profiles_.emplace(std::move(key), read_motion(config)).first->second;
}

std::optional<AnimationMotion> AnimationMetadata::read_motion(ModelConfig const &config)
{
    if (config.path.value().empty())
        return std::nullopt;
    auto path = root_ / path_from_utf8(config.path.value());
    path.replace_extension(".motion.yaml");
    if (!std::filesystem::exists(path))
        return std::nullopt;
    std::ifstream stream{path};
    if (!stream)
        throw Error("cannot open animation motion file {}", path.string());
    auto const file =
        rfl::yaml::read<motion_config::MotionFile, rfl::NoOptionals, rfl::NoExtraFields>(stream);
    if (!file)
        throw Error("cannot read animation motion file {}: {}", path.string(), file.error().what());
    auto const [attack_start, attack_end] = file->attack_window.value();
    if (!(attack_start >= 0 && attack_start < attack_end && attack_end <= 1))
        throw Error("invalid attack window in {}", path.string());
    AnimationMotion motion{.attack_start = attack_start * combat::swing_duration,
                           .attack_end = attack_end * combat::swing_duration};
    for (auto const &[name, entry] : file->actions) {
        auto const action = rfl::string_to_enum<CharacterAnimation>(name);
        if (!action || *action == CharacterAnimation::Count || !loops(entry.next.value()) ||
            !(entry.next_phase.value() >= 0 && entry.next_phase.value() < 1) ||
            !std::isfinite(entry.turn.value()) || !std::isfinite(entry.speed_from.value()) ||
            !std::isfinite(entry.speed_to.value()) || entry.speed_from.value() < 0 ||
            entry.speed_to.value() < 0)
            throw Error("invalid animation motion action {} in {}", name, path.string());
        auto const binding = config.animation_bindings.value().find(name);
        auto const &clip =
            binding == config.animation_bindings.value().end() ? entry.clip : binding->second;
        auto const duration = this->duration(config, clip);
        if (!std::isfinite(duration) || duration <= 0)
            throw Error("animation {} must have a positive duration", clip);
        motion.clips[static_cast<std::size_t>(*action)] = {clip,
                                                           duration,
                                                           entry.speed_from.value(),
                                                           entry.speed_to.value(),
                                                           entry.next.value(),
                                                           entry.next_phase.value(),
                                                           entry.turn.value()};
    }
    for (auto const action :
         {CharacterAnimation::Idle, CharacterAnimation::Walk, CharacterAnimation::Sprint})
        if (motion[action].duration == 0)
            throw Error("animation motion file {} is missing {}", path.string(),
                        rfl::enum_to_string(action));
    return motion;
}

std::optional<TimedCharacterAnimation> Character::timed_animation() const
{
    if (!timed_motion_)
        return std::nullopt;
    auto const &profile = *animation_motion_;
    if (dead())
        return profile[CharacterAnimation::Death].duration > 0
                   ? std::optional{TimedCharacterAnimation{CharacterAnimation::Death,
                                                           reaction_time_}}
                   : std::nullopt;
    if (reacting_to_hit())
        return profile[CharacterAnimation::HitReact].duration > 0
                   ? std::optional{TimedCharacterAnimation{CharacterAnimation::HitReact,
                                                           reaction_time_}}
                   : std::nullopt;
    if (attack_progress() < 1) {
        auto const duration = profile[CharacterAnimation::Attack].duration;
        return duration > 0 ? std::optional{TimedCharacterAnimation{CharacterAnimation::Attack,
                                                                    attack_progress() * duration}}
                            : std::nullopt;
    }
    return debug_flying() ? std::nullopt : timed_motion_;
}

void Character::update_animation_motion(float delta_seconds, Continent const &continent,
                                        CharacterIntent const &intent, std::span<Tree const> trees,
                                        std::span<OreNode const> ores)
{
    auto &animation = *timed_motion_;
    auto const &profile = *animation_motion_;
    auto const start = [&](CharacterAnimation clip, CharacterAnimation fallback) {
        animation = {profile[clip].duration > 0 ? clip : fallback};
        animation_turn_start_ = body_yaw();
    };
    WorldCollision const collision{continent, trees, ores};
    auto const body = collision_body();
    auto const before = position();
    running_ = false;

    if (dead() || reacting_to_hit() || (!preparing_attack_ && attack_progress() < 1)) {
        animation = {};
        motion_.update(delta_seconds, collision, body, transform_.position, {});
        moving_ = false;
        return;
    }

    glm::vec3 const move{intent.move.x, 0, intent.move.y};
    float const strength = std::min(glm::length(move), 1.0F);
    bool const wants_move = strength > 0;
    bool const sprint =
        !preparing_attack_ && intent.sprint && crouch_amount_ == 0 && prone_amount_ == 0;
    float const posture_speed =
        glm::mix(glm::mix(1.0F, 0.5F, crouch_amount_), 0.15F, prone_amount_);
    float const preparation_speed = preparing_attack_ ? combat::preparation_move_scale : 1.0F;
    auto const facing =
        wants_move && intent.face_movement ? move : intent.body_direction.value_or(glm::vec3{});
    auto const target_yaw = facing.x != 0 || facing.z != 0
                                ? glm::degrees(std::atan2(-facing.x, -facing.z))
                                : intent.body_yaw.value_or(body_yaw());

    while (delta_seconds > 0) {
        float const turn = std::remainder(target_yaw - body_yaw(), 360.0F);
        float const turn_size = std::abs(turn);
        bool const left = turn > 0;
        if (loops(animation.clip)) {
            bool const idle = animation.clip == CharacterAnimation::Idle;
            bool const sprinting = animation.clip == CharacterAnimation::Sprint;
            auto const &loop = profile[animation.clip];
            float const half_cycle = loop.duration * 0.5F;
            bool const left_foot = animation.seconds == 0;
            bool const planted = left_foot || animation.seconds == half_cycle;
            if (idle && !intent.body_yaw && turn_size >= 67.5F) {
                start(turn_size >= 135 ? (left ? CharacterAnimation::TurnLeft180
                                               : CharacterAnimation::TurnRight180)
                                       : (left ? CharacterAnimation::TurnLeft90
                                               : CharacterAnimation::TurnRight90),
                      CharacterAnimation::Idle);
                if (animation.clip == CharacterAnimation::Idle)
                    set_body_yaw(target_yaw);
            }
            else if (idle && wants_move) {
                set_body_yaw(target_yaw);
                start(sprint ? CharacterAnimation::SprintStart : CharacterAnimation::WalkStart,
                      sprint ? CharacterAnimation::Sprint : CharacterAnimation::Walk);
            }
            else if (!idle && planted &&
                     (!wants_move || (turn_size >= 67.5F && intent.face_movement))) {
                start(sprinting ? (left_foot ? CharacterAnimation::SprintStopLeft
                                             : CharacterAnimation::SprintStopRight)
                                : (left_foot ? CharacterAnimation::WalkStopLeft
                                             : CharacterAnimation::WalkStopRight),
                      CharacterAnimation::Idle);
            }
            else if (!idle && left_foot && sprinting != sprint) {
                start(sprinting ? CharacterAnimation::SprintToWalk
                                : CharacterAnimation::WalkToSprint,
                      sprinting ? CharacterAnimation::Walk : CharacterAnimation::Sprint);
            }
            else if (!idle && left_foot && intent.face_movement && turn_size >= 22.5F) {
                start(sprinting ? (left ? CharacterAnimation::SprintTurnLeft
                                        : CharacterAnimation::SprintTurnRight)
                                : (left ? CharacterAnimation::WalkTurnLeft
                                        : CharacterAnimation::WalkTurnRight),
                      sprinting ? CharacterAnimation::Sprint : CharacterAnimation::Walk);
                if (loops(animation.clip))
                    set_body_yaw(target_yaw);
            }
            else if (idle || (wants_move && (intent.body_yaw || turn_size < 22.5F))) {
                set_body_yaw(target_yaw);
            }
        }

        auto const &clip = profile[animation.clip];
        bool const looping = loops(animation.clip);
        float const boundary = looping && animation.clip != CharacterAnimation::Idle &&
                                       animation.seconds < clip.duration * 0.5F
                                   ? clip.duration * 0.5F
                                   : clip.duration;
        float const step = std::min(delta_seconds, boundary - animation.seconds);
        float const previous = animation.seconds / clip.duration;
        animation.seconds = std::min(boundary, animation.seconds + step);
        float const progress = animation.seconds / clip.duration;
        if (clip.turn != 0) {
            set_body_yaw(animation_turn_start_ +
                         clip.turn * progress * progress * (3 - 2 * progress));
        }
        bool const stopping = clip.speed_from > 0 && clip.speed_to == 0;
        if (wants_move && !stopping && clip.turn == 0) {
            animation_move_direction_ =
                intent.face_movement ? body_heading() : move / glm::length(move);
        }
        else if (clip.turn != 0) {
            animation_move_direction_ = body_heading();
        }
        float const speed = std::lerp(clip.speed_from, clip.speed_to, (previous + progress) * 0.5F);
        motion_.update(step, collision, body, transform_.position,
                       animation_move_direction_ * speed * posture_speed * preparation_speed *
                           (wants_move && !stopping ? strength : 1));
        running_ = !preparing_attack_ && posture_speed == 1 &&
                   speed > profile[CharacterAnimation::Walk].speed_to;
        delta_seconds -= step;
        if (animation.seconds == clip.duration)
            animation = looping ? TimedCharacterAnimation{animation.clip}
                                : TimedCharacterAnimation{
                                      clip.next, clip.next_phase * profile[clip.next].duration};
    }
    auto const displacement = position() - before;
    moving_ = glm::length(glm::vec2{displacement.x, displacement.z}) > 0.0001F;
    ambient_requests_blocked_ |= animation.clip != CharacterAnimation::Idle;
}

} // namespace lc1
