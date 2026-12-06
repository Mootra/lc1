#pragma once

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <rfl/DefaultVal.hpp>

namespace lc1 {
struct OreNodeDefinition {
    float radius = 0.6F;
    float height = 2;
    float respawn_seconds = 60;
};

struct OreNodeInstance {
    std::array<float, 3> position{};
    unsigned remaining = 3;
    unsigned produced = 0;
    std::array<bool, 3> drops{};
    float recovery = 0;
    std::uint32_t round = 0;
    rfl::DefaultVal<std::array<std::optional<std::array<float, 3>>, 3>> drop_positions{};
};

struct OreNode {
    std::uint32_t keyid;
    OreNodeDefinition definition;
    OreNodeInstance instance;

    glm::vec3 position() const
    {
        auto const &p = instance.position;
        return {p[0], p[1], p[2]};
    }

    glm::vec3 size() const
    {
        return glm::vec3{2 * definition.radius, definition.height, 2 * definition.radius} *
               (instance.remaining == 0 ? glm::vec3{0.75F, 0.08F, 0.75F} : glm::vec3{1});
    }

    glm::vec3 drop_position(unsigned index) const
    {
        if (auto const &saved = instance.drop_positions.value()[index])
            return {(*saved)[0], (*saved)[1], (*saved)[2]};
        // Preserve positions of drops written before hit locations were saved.
        return position() + glm::vec3{(static_cast<float>(index) - 1) * 0.5F, 0.15F, -1};
    }
};

struct OrePickup {
    std::uint32_t node;
    unsigned drop;
};
} // namespace lc1
