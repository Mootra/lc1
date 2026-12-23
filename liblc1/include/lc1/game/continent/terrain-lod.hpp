#pragma once

#include "lc1/game/continent/continent.hpp"
#include <compare>
#include <glm/vec2.hpp>
#include <vector>

namespace lc1 {

// Coordinates and span in base chunks. A zero span denotes one editable chunk.
// Coarser neighbours add vertices only along the shared side of a transition.
struct TerrainNode {
    int x, z, span;

    static constexpr float border_spacing = 1.F;

    enum Edge { West = 1, East = 2, North = 4, South = 8 };

    unsigned finer_edges = 0;
    auto operator<=>(TerrainNode const &) const = default;
};

// A disjoint cover of [0, extent) clipped at the east and south map edges.
std::vector<TerrainNode> terrain_lod(glm::ivec2 extent, glm::ivec2 focus);

struct TerrainGrid {
    std::vector<glm::vec2> points;
    std::vector<std::uint32_t> indices;
};

// Exterior grid for a non-editable node (positive span).
TerrainGrid terrain_grid(TerrainNode node, GroundBounds bounds, float chunk_size);

} // namespace lc1
