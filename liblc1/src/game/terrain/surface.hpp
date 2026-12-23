#pragma once

#include "lc1/game/terrain/terrain.hpp"

namespace lc1 {
// Both borrows live for one sweep, including all of its substeps.
struct TerrainSurface {
    Continent const &continent;
    Terrain const &terrain;

    std::vector<TerrainTriangle> cells(glm::ivec3 first, glm::ivec3 last) const;

    // Consecutive vertical substeps sample the same columns.
    mutable glm::ivec2 first_column{}, size{};
    mutable std::vector<float> heights{};
};
} // namespace lc1
