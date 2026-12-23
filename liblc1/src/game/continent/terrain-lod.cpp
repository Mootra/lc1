#include "lc1/game/continent/terrain-lod.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace lc1 {

std::vector<TerrainNode> terrain_lod(glm::ivec2 extent, glm::ivec2 focus)
{
    std::vector<TerrainNode> nodes;
    // Split the focus node and its eight neighbours at every scale. The one-node
    // apron guarantees that adjacent leaves differ by at most one subdivision.
    auto visit = [&](this auto const &self, int x, int z, int span) -> void {
        if (x >= extent.x || z >= extent.y)
            return;
        auto split = [&](int u, int v) {
            return focus.x >= u - span && focus.x < u + 2 * span && focus.y >= v - span &&
                   focus.y < v + 2 * span;
        };
        if (split(x, z)) {
            if (span == 1) {
                nodes.push_back({x, z, 0});
                return;
            }
            int const half = span / 2;
            for (int i = 0; i < 4; ++i)
                self(x + (i & 1) * half, z + (i >> 1) * half, half);
            return;
        }
        TerrainNode node{x, z, span};
        if (x > 0 && split(x - span, z))
            node.finer_edges |= TerrainNode::West;
        if (x + span < extent.x && split(x + span, z))
            node.finer_edges |= TerrainNode::East;
        if (z > 0 && split(x, z - span))
            node.finer_edges |= TerrainNode::North;
        if (z + span < extent.y && split(x, z + span))
            node.finer_edges |= TerrainNode::South;
        nodes.push_back(node);
    };
    visit(0, 0,
          static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::max(extent.x, extent.y)))));
    return nodes;
}

// Regular interior. On an edge facing finer terrain, fan only the bordering
// cells to the neighbour's samples. Anchor subdivisions at the lower end even
// for the truncated last row/column of a non-power-of-two map.
TerrainGrid terrain_grid(TerrainNode node, GroundBounds bounds, float chunk_size)
{
    TerrainGrid grid;
    float const spacing = node.span * chunk_size / 64.F;
    auto const count = glm::ivec2(glm::ceil((bounds.max - bounds.min) / spacing));
    auto const pitch = static_cast<std::uint32_t>(count.x + 1);
    grid.points.reserve((count.y + 1) * pitch);
    grid.indices.reserve(6 * count.x * count.y);
    for (int z = 0; z <= count.y; ++z)
        for (int x = 0; x <= count.x; ++x)
            grid.points.push_back(glm::min(bounds.min + glm::vec2(x, z) * spacing, bounds.max));

    for (int z = 0; z < count.y; ++z)
        for (int x = 0; x < count.x; ++x) {
            auto const a = z * pitch + x, b = a + pitch, c = b + 1, d = a + 1;
            unsigned edges = 0;
            if (!x)
                edges |= TerrainNode::West;
            if (!z)
                edges |= TerrainNode::North;
            if (x + 1 == count.x)
                edges |= TerrainNode::East;
            if (z + 1 == count.y)
                edges |= TerrainNode::South;
            edges &= node.finer_edges;
            if (!edges) {
                grid.indices.insert(grid.indices.end(), {b, c, d, b, d, a});
                continue;
            }
            auto const center = static_cast<std::uint32_t>(grid.points.size());
            grid.points.push_back((grid.points[a] + grid.points[c]) * .5F);
            auto fan = [&](std::uint32_t from, std::uint32_t to, TerrainNode::Edge side, int axis) {
                auto prev = from;
                if (edges & side) {
                    auto p = glm::min(grid.points[from], grid.points[to]);
                    float const step = node.span == 1 ? TerrainNode::border_spacing : spacing / 2;
                    float const length = std::abs(grid.points[to][axis] - grid.points[from][axis]);
                    int const n = static_cast<int>(std::ceil(length / step));
                    float const start = p[axis];
                    for (int k = 1; k < n; ++k) {
                        p[axis] = start + (to > from ? k : n - k) * step;
                        auto const next = static_cast<std::uint32_t>(grid.points.size());
                        grid.points.push_back(p);
                        grid.indices.insert(grid.indices.end(), {center, prev, next});
                        prev = next;
                    }
                }
                grid.indices.insert(grid.indices.end(), {center, prev, to});
            };
            fan(a, b, TerrainNode::West, 1);
            fan(b, c, TerrainNode::South, 0);
            fan(c, d, TerrainNode::East, 1);
            fan(d, a, TerrainNode::North, 0);
        }
    return grid;
}

} // namespace lc1
