#include "surface.hpp"
#include "density.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/terrain/terrain.hpp"
#include <algorithm>
#include <array>
#include <glm/glm.hpp>

namespace lc1 {
glm::vec3 Terrain::surface_normal(Continent const &continent, glm::vec3 position) const
{
    // All Freudenthal edges increase monotonically in each axis. The two
    // enclosing grid corners are the edge endpoints, even across a brick seam.
    auto const grid = position / spacing;
    glm::ivec3 const lo(glm::floor(grid)), hi(glm::ceil(grid));
    auto gradient = [&](glm::ivec3 p) {
        glm::vec3 result{};
        for (int axis = 0; axis < 3; ++axis) {
            glm::ivec3 d{0};
            d[axis] = 1;
            result[axis] = sample(continent, p + d).density - sample(continent, p - d).density;
        }
        return result;
    };
    auto g = gradient(lo);
    if (lo != hi) {
        auto const t = glm::fract(grid);
        g = glm::mix(g, gradient(hi), std::max({t.x, t.y, t.z}));
    }
    return glm::dot(g, g) > 0 ? glm::normalize(g) : glm::vec3(0, 1, 0);
}

std::vector<TerrainTriangle> Terrain::surface(Continent const &continent, ChunkCoord chunk) const
{
    // Freudenthal subdivision around the same low-to-high diagonal on every shared face.
    auto const origin = glm::ivec3{chunk.x, chunk.y, chunk.z} * chunk_cells;
    return surface_cells(continent, origin, origin + chunk_cells);
}

namespace {
struct DensityGrid {
    glm::ivec3 first, size;
    std::vector<std::int16_t> field;

    DensityGrid(Continent const &continent, Terrain const &terrain, glm::ivec3 low, glm::ivec3 high)
        : first(low), size(high - low + 1)
    {
        field.reserve(size.x * size.y * size.z);
        for (int z = low.z; z <= high.z; ++z)
            for (int y = low.y; y <= high.y; ++y)
                for (int x = low.x; x <= high.x; ++x)
                    field.push_back(terrain.sample(continent, {x, y, z}).density);
    }

    std::int16_t operator()(glm::ivec3 point) const
    {
        auto const p = point - first;
        return field[p.x + size.x * (p.y + size.y * p.z)];
    }
};

void polygonize(std::vector<TerrainTriangle> &mesh, glm::ivec3 cell, auto const &read)
{
    constexpr int tetrahedra[6][4] = {{0, 1, 3, 7}, {0, 3, 2, 7}, {0, 2, 6, 7},
                                      {0, 6, 4, 7}, {0, 4, 5, 7}, {0, 5, 1, 7}};

    std::array<float, 8> f;
    std::array<glm::vec3, 8> p;
    unsigned mask = 0;
    for (int i = 0; i < 8; ++i) {
        auto const point = cell + glm::ivec3{i & 1, (i >> 1) & 1, i >> 2};
        f[i] = read(point);
        // Apply one near-zero rule per lattice point. Snapping individual
        // edges independently can invert triangles at a shallow slope.
        if (f[i] != 0 && std::abs(f[i]) < 128.F)
            f[i] = std::copysign(128.F, f[i]);
        p[i] = glm::vec3(point) * Terrain::spacing;
        if (f[i] < 0)
            mask |= 1U << i;
    }
    if (mask == 0 || mask == 255)
        return;
    for (auto const &tet : tetrahedra) {
        int in[4], out[4], a = 0, b = 0;
        for (int i : tet) {
            if (f[i] < 0)
                in[a++] = i;
            else
                out[b++] = i;
        }
        if (!a || !b)
            continue;
        auto edge = [&](int i, int j) {
            int u = in[i], v = out[j];
            if (f[v] == 0)
                return p[v];
            float const t = f[u] / (f[u] - f[v]);
            return p[u] + (p[v] - p[u]) * t;
        };
        auto emit = [&](glm::vec3 u, glm::vec3 v, glm::vec3 w) {
            auto normal = glm::cross(v - u, w - u);
            auto orientation = glm::dot(normal, p[out[0]] - p[in[0]]);
            if (orientation == 0)
                return;
            if (orientation < 0)
                std::swap(v, w);
            mesh.push_back({u, v, w});
        };
        if (a == 1)
            emit(edge(0, 0), edge(0, 1), edge(0, 2));
        else if (b == 1)
            emit(edge(0, 0), edge(1, 0), edge(2, 0));
        else {
            emit(edge(0, 0), edge(1, 0), edge(1, 1));
            emit(edge(0, 0), edge(1, 1), edge(0, 1));
        }
    }
}
} // namespace

std::vector<TerrainTriangle> Terrain::surface_cells(Continent const &continent, glm::ivec3 origin,
                                                    glm::ivec3 last) const
{
    std::vector<TerrainTriangle> mesh;
    DensityGrid const grid{continent, *this, origin, last};
    for (int z = origin.z; z < last.z; ++z)
        for (int y = origin.y; y < last.y; ++y)
            for (int x = origin.x; x < last.x; ++x)
                polygonize(mesh, {x, y, z}, grid);
    return mesh;
}

std::vector<TerrainTriangle> TerrainSurface::cells(glm::ivec3 origin, glm::ivec3 last) const
{
    constexpr auto spacing = Terrain::spacing;
    constexpr int side = Terrain::brick_cells;
    auto const n = last - origin + 1;
    if (static_cast<std::int64_t>(n.x) * n.y * n.z <= side * side * side)
        return terrain.surface_cells(continent, origin, last);
    std::vector<TerrainTriangle> mesh;
    // Outside edits and tunnels density changes sign only once per column.
    // Keep the original Z/Y/X order: equal-time contacts depend on it.
    auto height = [&](int x, int z) -> float & { return heights[z * n.x + x]; };
    glm::ivec2 const first{origin.x, origin.z}, extent{n.x, n.z};
    if (first != first_column || extent != size) {
        first_column = first;
        size = extent;
        heights.resize(n.x * n.z);
        for (int z = 0; z < n.z; ++z)
            for (int x = 0; x < n.x; ++x)
                height(x, z) =
                    Terrain::relief(continent, glm::vec2(origin.x + x, origin.z + z) * spacing);
    }

    auto detailed = [&](glm::ivec3 a, glm::ivec3 b) {
        auto const low = glm::vec3(a) * spacing, high = glm::vec3(b) * spacing;
        if (terrain.overlaps(low, high))
            return true;
        for (auto const &t : continent.tunnels()) {
            // Beyond the blend and stored density band the cut cannot change a sample.
            float const margin = t.radius + Terrain::tunnel_blend + density::band;
            if (glm::all(glm::lessThanEqual(low, glm::max(t.from, t.to) + margin)) &&
                glm::all(glm::greaterThanEqual(high, glm::min(t.from, t.to) - margin)))
                return true;
        }
        return false;
    };

    // Only materialise 3D samples in bricks near a cave or an edit.
    int const columns = (n.x - 2) / side + 1;
    std::vector<std::optional<DensityGrid>> detail;
    for (int slab = 0; slab < n.z - 1; slab += side) {
        int const limit = std::min(slab + side, n.z - 1);
        int first_detail = n.y - 1, last_detail = 0;
        detail.clear();
        if (detailed(origin + glm::ivec3(0, 0, slab), {last.x, last.y, origin.z + limit})) {
            detail.resize(columns * ((n.y - 2) / side + 1));
            for (int y = 0; y < n.y - 1; y += side)
                for (int x = 0; x < n.x - 1; x += side) {
                    auto const a = origin + glm::ivec3(x, y, slab);
                    auto const b = glm::min(a + side, last);
                    if (!detailed(a, b))
                        continue;
                    detail[(y / side) * columns + x / side].emplace(continent, terrain, a, b);
                    first_detail = std::min(first_detail, y);
                    last_detail = std::max(last_detail, b.y - origin.y);
                }
        }
        for (int z = slab; z < limit; ++z) {
            auto const row = heights.begin() + z * n.x;
            auto const [bottom, top] = std::minmax_element(row, row + 2 * n.x);
            int const begin = std::min(
                first_detail, static_cast<int>(std::floor(*bottom / spacing)) - 1 - origin.y);
            int const end =
                std::max(last_detail, static_cast<int>(std::ceil(*top / spacing)) - origin.y);
            for (int y = std::max(0, begin); y < std::min(end, n.y - 1); ++y) {
                float const base = (origin.y + y) * spacing;
                for (int x = 0; x < n.x - 1; ++x) {
                    auto const cell = origin + glm::ivec3(x, y, z);
                    if (!detail.empty()) {
                        auto const &grid = detail[(y / side) * columns + x / side];
                        if (grid) {
                            polygonize(mesh, cell, *grid);
                            continue;
                        }
                    }
                    auto const a = height(x, z), b = height(x + 1, z), c = height(x, z + 1),
                               d = height(x + 1, z + 1);
                    if (std::max({a, b, c, d}) <= base ||
                        density::quantize(base + spacing - std::min({a, b, c, d})) < 0)
                        continue;
                    polygonize(mesh, cell, [&](glm::ivec3 p) {
                        return density::quantize(p.y * spacing -
                                                 height(p.x - origin.x, p.z - origin.z));
                    });
                }
            }
        }
    }
    return mesh;
}
} // namespace lc1
