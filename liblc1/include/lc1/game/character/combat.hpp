#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace lc1 {
enum class CombatBehavior { Passive, Defensive, Aggressive };
enum class AttackDirection { Overhead, Left, Right, Thrust };
} // namespace lc1

namespace lc1::combat {
// Normalized attack timeline, matching the default Swing clip.
inline constexpr float windup = 0.12F;
inline constexpr float active_end = 0.28F;
inline constexpr float swing_duration = 0.55F;
inline constexpr float cooldown = 2.0F;
inline constexpr float preparation_move_scale = 0.2F;
inline constexpr float grip_height_scale = 1.05F / 1.8F;
inline constexpr float hit_duration = 0.3F;
inline constexpr float death_duration = 0.6F;

// The axe hand follows through toward the feet, then returns during recovery.
inline float axe_lowering(float height, float phase)
{
    return height * 0.15F * std::clamp(phase <= 1 ? phase : 2 - phase, 0.0F, 1.0F);
}

// Local blade endpoint relative to the grip, in units of weapon range.
inline glm::vec3 blade_endpoint(AttackDirection direction, float active_progress)
{
    switch (direction) {
    case AttackDirection::Left:
    case AttackDirection::Right: {
        float const angle = glm::radians(glm::mix(-75.0F, 75.0F, active_progress)) *
                            (direction == AttackDirection::Left ? 1.0F : -1.0F);
        return {std::sin(angle), 0, -std::cos(angle)};
    }
    case AttackDirection::Thrust:
        return {0, 0, -glm::mix(0.25F, 1.0F, active_progress)};
    case AttackDirection::Overhead: {
        float const pitch = glm::radians(glm::mix(25.0F, -180.0F, active_progress));
        return {0, std::cos(pitch), std::sin(pitch)};
    }
    }
    std::unreachable();
}
} // namespace lc1::combat
