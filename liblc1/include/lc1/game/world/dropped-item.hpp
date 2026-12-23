#pragma once

#include <glm/vec3.hpp>
#include <rfl/DefaultVal.hpp>

#include <array>
#include <cstdint>
#include <optional>

namespace lc1 {

// Each entry is one independently collectible item.
struct DroppedItem {
    std::uint32_t resource;
    std::array<float, 3> position;
    rfl::DefaultVal<std::optional<float>> fit_half_width{};

    glm::vec3 point() const { return {position[0], position[1], position[2]}; }
};

} // namespace lc1
