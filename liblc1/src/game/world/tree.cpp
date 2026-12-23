#include "lc1/game/world/tree.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace lc1 {
glm::vec3 Tree::position() const
{
    auto const &p = instance.position;
    return {p[0], p[1], p[2]};
}

glm::mat4 Tree::transform() const
{
    auto const base = glm::translate(glm::mat4{1}, position());
    return glm::scale(glm::rotate(base, definition.yaw.value(), glm::vec3{0, 1, 0}),
                      glm::vec3{definition.scale.value()});
}

glm::vec3 Tree::grip_position() const
{
    auto const &p = instance.log_offset;
    // Root of the fallen stem at the end of the authored Fell animation.
    return glm::vec3{transform() * glm::vec4{p[0] + .472869F, p[1] + .618059F, p[2] + .050466F, 1}};
}

bool Tree::fallen() const
{
    return instance.cuts == definition.cuts_required && instance.fall_time >= fall_duration;
}
} // namespace lc1

namespace lc1 {
bool Tree::segmented() const
{
    return section_detached(0) && section_detached(1) && section_detached(2);
}

bool Tree::section_detached(unsigned section) const
{
    // Completed logs from the previous save format remain available for pickup.
    return instance.detached.value()[section] ||
           (instance.section_cuts.value()[0] == 2 && instance.section_cuts.value()[1] == 2);
}

glm::vec3 Tree::section_position(unsigned section) const
{
    auto const offset = glm::vec3{section_length * (.5F + section),
                                  section_detached(section) ? -.618059F : -.38F, 0};
    return grip_position() + glm::mat3{transform()} * offset +
           glm::vec3{0, instance.ground_offsets.value()[section], 0};
}

TreeBounds Tree::section_bounds(unsigned section) const
{
    auto const point = section_position(section);
    float const r = definition.trunk_radius;
    auto const basis = glm::mat3{transform()};
    auto const half = glm::abs(basis[0]) * (section_length * .5F) +
                      glm::abs(basis[2]) * (r / definition.scale.value());
    return {point - half, point + half + glm::vec3{0, 2 * r, 0}};
}

std::vector<TreeBounds> Tree::collision_boxes() const
{
    auto const p = position();
    auto const r = definition.trunk_radius;
    std::vector<TreeBounds> boxes{
        {p - glm::vec3{r, 0, r},
         p + glm::vec3{r,
                       (instance.cuts < definition.cuts_required ? 8.0F : 0.65F) *
                           definition.scale.value(),
                       r}}};
    if (fallen()) {
        for (unsigned i = 0; i < 3; ++i) {
            if (instance.collected.value()[i])
                continue;
            boxes.push_back(section_bounds(i));
        }
    }
    return boxes;
}
} // namespace lc1
