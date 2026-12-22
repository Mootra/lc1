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

std::vector<TerrainTriangle> Terrain::surface_cells(Continent const &continent, glm::ivec3 origin,
                                                    glm::ivec3 last) const
{
    constexpr int tetrahedra[6][4] = {{0, 1, 3, 7}, {0, 3, 2, 7}, {0, 2, 6, 7},
                                      {0, 6, 4, 7}, {0, 4, 5, 7}, {0, 5, 1, 7}};
    auto const n = last - origin + 1;
    std::vector<std::int16_t> field(n.x * n.y * n.z);
    auto index = [n](glm::ivec3 p) { return p.x + n.x * (p.y + n.y * p.z); };
    for (int z = 0; z < n.z; ++z)
        for (int y = 0; y < n.y; ++y)
            for (int x = 0; x < n.x; ++x) {
                glm::ivec3 p{x, y, z};
                field[index(p)] = sample(continent, origin + p).density;
            }
    std::vector<TerrainTriangle> mesh;
    for (int z = 0; z < n.z - 1; ++z)
        for (int y = 0; y < n.y - 1; ++y)
            for (int x = 0; x < n.x - 1; ++x) {
                std::array<float, 8> f;
                std::array<glm::vec3, 8> p;
                unsigned mask = 0;
                for (int i = 0; i < 8; ++i) {
                    glm::ivec3 const point{x + (i & 1), y + ((i >> 1) & 1), z + (i >> 2)};
                    f[i] = field[index(point)];
                    // Apply one near-zero rule per lattice point. Snapping individual
                    // edges independently can invert triangles at a shallow slope.
                    if (f[i] != 0 && std::abs(f[i]) < 128.F)
                        f[i] = std::copysign(128.F, f[i]);
                    p[i] = glm::vec3(origin + point) * spacing;
                    if (f[i] < 0)
                        mask |= 1U << i;
                }
                if (mask == 0 || mask == 255)
                    continue;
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
    return mesh;
}
} // namespace lc1
