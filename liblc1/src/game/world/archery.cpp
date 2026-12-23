#include "lc1/game/character/ai-character-controller.hpp"
#include "lc1/game/physics/world-collision.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/world/game-world.hpp"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

namespace lc1 {
namespace {
constexpr float radius = .02F;

std::optional<float> intersect(Character const &actor, glm::vec3 from, glm::vec3 to)
{
    if (actor.dead() || actor.debug_flying())
        return {};
    float const w = actor.half_width() + radius;
    if (actor.position().x < std::min(from.x, to.x) - w ||
        actor.position().x > std::max(from.x, to.x) + w ||
        actor.position().z < std::min(from.z, to.z) - w ||
        actor.position().z > std::max(from.z, to.z) + w)
        return {};
    return segment_box_fraction(from, to, actor.position() - glm::vec3{w, radius, w},
                                actor.position() + glm::vec3{w, actor.height() + radius, w});
}
} // namespace

bool GameWorld::aim_bow(Character &shooter, Character const &target,
                        WorldCollision const &collision)
{
    auto const *weapon = shooter.main_hand();
    if (!weapon || weapon->definition().kind() != WeaponKind::Ranged ||
        !shooter.bag().quantity_of(game::arrow.keyid))
        return false;
    auto const from = shooter.eye_position();
    auto const to = target.eye_position() - glm::vec3{0, .1F, 0};
    auto delta = to - from;
    float const distance2 = glm::dot(delta, delta);
    float const range = weapon->definition().property().range;
    if (distance2 <= 0 || distance2 > range * range || collision.segment_blocked(from, to, radius))
        return false;
    for (auto const *other : character_roster_)
        if (other != &shooter && other != &target && intersect(*other, from, to))
            return false;
    // Solve for the shorter flight time of the two possible trajectories.
    float const g = settings_.physics.gravity;
    float const b = Arrow::full_speed * Arrow::full_speed - g * delta.y;
    float const discriminant = b * b - g * g * distance2;
    if (discriminant < 0 || b <= 0)
        return false;
    delta.y += g * distance2 / (b + std::sqrt(discriminant));
    shooter.ai_controller()->draw_bow(glm::normalize(delta));
    return true;
}

void GameWorld::update_arrows(float dt)
{
    WorldCollision const collision{continent_, trees_, ore_nodes_, &terrain_};
    glm::vec3 const gravity{0, -settings_.physics.gravity, 0};
    std::erase_if(arrows_, [&](Arrow &arrow) {
        for (float left = dt; left > 0;) {
            float const step = std::min(left, 1.F / 60);
            left -= step;
            auto const displacement = (arrow.velocity + .5F * step * gravity) * step;
            float const length = glm::length(displacement);
            auto const start = arrow.position;
            auto end =
                start + displacement * (length > arrow.remaining ? arrow.remaining / length : 1.F);
            Character *victim = nullptr;
            for (auto *other : character_roster_) {
                if (other->id() == arrow.shooter)
                    continue;
                if (auto hit = intersect(*other, start, end)) {
                    end = glm::mix(start, end, *hit);
                    victim = other;
                }
            }
            if (collision.segment_blocked(start, end, radius))
                return true;
            if (victim) {
                if (!victim->blocks_with_shield(start)) {
                    auto &shooter = character(arrow.shooter);
                    float damage = arrow.damage;
                    if (relations_.dueling(arrow.shooter.value, victim->id().value))
                        damage = std::min(damage, std::max(0.F, victim->health() - 1.F));
                    if (damage > 0) {
                        victim->take_damage(damage);
                        record_hit(shooter, *victim);
                    }
                }
                return true;
            }
            arrow.remaining -= length;
            if (arrow.remaining <= 0)
                return true;
            arrow.position = end;
            arrow.velocity += gravity * step;
        }
        return false;
    });
    // Shots released at this tick boundary start flying on the next step.
    for (auto *actor : character_roster_)
        if (auto shot = actor->take_arrow())
            arrows_.push_back(*shot);
}
} // namespace lc1
