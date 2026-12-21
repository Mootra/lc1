#include "lc1/game/world/tree.hpp"

namespace lc1 {
glm::vec3 Tree::position() const
{
    auto const &p = instance.position;
    return {p[0], p[1], p[2]};
}

glm::vec3 Tree::grip_position() const
{
    auto const &p = instance.log_offset;
    // Root of the fallen stem at the end of the authored Fell animation.
    return position() + glm::vec3{p[0] + 0.472869F, p[1] + 0.618059F, p[2] + 0.050466F};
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
    return grip_position() + glm::vec3{section_length * (0.5F + section),
                                       section_detached(section) ? -0.618059F : -0.38F, 0};
}

std::vector<TreeBounds> Tree::collision_boxes() const
{
    auto const p = position();
    auto const r = definition.trunk_radius;
    std::vector<TreeBounds> boxes{
        {p - glm::vec3{r, 0, r},
         p + glm::vec3{r, instance.cuts < definition.cuts_required ? 8.0F : 0.65F, r}}};
    if (fallen()) {
        for (unsigned i = 0; i < 3; ++i) {
            if (instance.collected.value()[i])
                continue;
            auto const center = section_position(i);
            // The three authored log sections share the same axis and diameter.
            boxes.push_back({center - glm::vec3{section_length * 0.5F, 0, r},
                             center + glm::vec3{section_length * 0.5F, 2 * r, r}});
        }
    }
    return boxes;
}
} // namespace lc1
