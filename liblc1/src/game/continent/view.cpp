#include "lc1/game/continent/view.hpp"

#include "lc1/game/continent/continent.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/hash.hpp>
#include <unordered_map>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <future>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <spdlog/spdlog.h>

namespace lc1 {
namespace {

// Smooth value noise; wrapping the lattice also makes the generated maps seamless.
float ground_noise(glm::vec2 point, int period)
{
    auto const cell = glm::ivec2{glm::floor(point)};
    auto const f = glm::fract(point);
    auto const t = f * f * (3.0F - 2.0F * f);
    auto hash = [period](int x, int y) {
        x = (x % period + period) % period;
        y = (y % period + period) % period;
        auto value =
            static_cast<std::uint32_t>(x) * 374761393U + static_cast<std::uint32_t>(y) * 668265263U;
        value = (value ^ (value >> 13)) * 1274126177U;
        return static_cast<float>((value ^ (value >> 16)) & 0xffffU) / 65535.0F;
    };
    return glm::mix(glm::mix(hash(cell.x, cell.y), hash(cell.x + 1, cell.y), t.x),
                    glm::mix(hash(cell.x, cell.y + 1), hash(cell.x + 1, cell.y + 1), t.x), t.y);
}

constexpr float ground_texture_metres = 4.0F;

struct Geometry {
    glm::vec3 origin;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;

    // u cross v points outwards: every generated face uses the same winding convention.
    void quad(glm::vec3 point, glm::vec3 u, glm::vec3 v, glm::vec3 color)
    {
        auto const first = static_cast<std::uint32_t>(vertices.size());
        auto const normal = glm::normalize(glm::cross(u, v));
        point -= origin;
        vertices.push_back({point, normal, color, {0.0F, 0.0F}});
        vertices.push_back({point + u, normal, color, {1.0F, 0.0F}});
        vertices.push_back({point + u + v, normal, color, {1.0F, 1.0F}});
        vertices.push_back({point + v, normal, color, {0.0F, 1.0F}});
        for (std::uint32_t offset : {0U, 1U, 2U, 0U, 2U, 3U})
            indices.push_back(first + offset);
    }

    void triangle(glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 color, bool two_sided = false)
    {
        auto const first = static_cast<std::uint32_t>(vertices.size());
        auto const normal = glm::normalize(glm::cross(b - a, c - a));
        vertices.push_back(
            {.position = a - origin, .normal = normal, .color = color, .uv = {0, 0}});
        vertices.push_back(
            {.position = b - origin, .normal = normal, .color = color, .uv = {0, 0}});
        vertices.push_back(
            {.position = c - origin, .normal = normal, .color = color, .uv = {0, 0}});
        indices.insert(indices.end(), {first, first + 1, first + 2});
        if (two_sided) {
            vertices.push_back(
                {.position = c - origin, .normal = -normal, .color = color, .uv = {0, 0}});
            vertices.push_back(
                {.position = b - origin, .normal = -normal, .color = color, .uv = {0, 0}});
            vertices.push_back(
                {.position = a - origin, .normal = -normal, .color = color, .uv = {0, 0}});
            indices.insert(indices.end(), {first + 3, first + 4, first + 5});
        }
    }

    void box(glm::vec3 min, glm::vec3 max, glm::vec3 color)
    {
        glm::vec3 const size = max - min;
        quad({max.x, min.y, max.z}, {0, 0, -size.z}, {0, size.y, 0}, color);
        quad({min.x, min.y, min.z}, {0, 0, size.z}, {0, size.y, 0}, color);
        quad({min.x, min.y, max.z}, {size.x, 0, 0}, {0, size.y, 0}, color);
        quad({max.x, min.y, min.z}, {-size.x, 0, 0}, {0, size.y, 0}, color);
        quad({min.x, max.y, max.z}, {size.x, 0, 0}, {0, 0, -size.z}, color);
        quad({min.x, min.y, min.z}, {size.x, 0, 0}, {0, 0, size.z}, color);
    }

    void ellipsoid(glm::vec3 center, glm::vec3 radii, glm::vec3 color)
    {
        constexpr int slices = 10, rings = 6;
        auto point = [&](int slice, int ring) {
            float const yaw = 2 * std::numbers::pi_v<float> * (slice % slices) / slices;
            float const pitch = std::numbers::pi_v<float> * (float(ring) / rings - 0.5F);
            return center + radii * glm::vec3{std::cos(pitch) * std::cos(yaw), std::sin(pitch),
                                              std::cos(pitch) * std::sin(yaw)};
        };
        for (int i = 0; i < slices; ++i)
            for (int j = 0; j < rings; ++j) {
                auto const a = point(i, j), b = point(i + 1, j), c = point(i, j + 1),
                           d = point(i + 1, j + 1);
                if (j > 0)
                    triangle(a, c, b, color);
                if (j < rings - 1)
                    triangle(b, c, d, color);
            }
    }

    void terrain_vertex(glm::vec3 point, glm::vec3 normal, glm::vec3 color)
    {
        vertices.push_back(
            {.position = point - origin, .normal = normal, .color = color, .uv = {}});
    }
};

glm::vec3 color_of(ContinentSurface surface)
{
    switch (surface) {
    case ContinentSurface::Grass:
        return {0.20F, 0.32F, 0.13F};
    case ContinentSurface::Road:
        return {0.48F, 0.35F, 0.20F};
    case ContinentSurface::Stone:
        return {0.42F, 0.44F, 0.43F};
    case ContinentSurface::Plaster:
        return {0.78F, 0.68F, 0.49F};
    case ContinentSurface::Roof:
        return {0.32F, 0.10F, 0.055F};
    case ContinentSurface::Wood:
        return {0.14F, 0.065F, 0.025F};
    case ContinentSurface::Window:
        return {0.045F, 0.095F, 0.12F};
    case ContinentSurface::Foliage:
        return {0.13F, 0.29F, 0.07F};
    case ContinentSurface::Canvas:
        return {0.63F, 0.55F, 0.30F};
    }
    return {1.0F, 0.0F, 1.0F};
}

glm::vec3 terrain_color(RegionType type)
{
    switch (type) {
    case RegionType::Plain:
        return color_of(ContinentSurface::Grass);
    case RegionType::Forest:
        return {0.10F, 0.22F, 0.08F};
    case RegionType::Mountain:
        return {0.35F, 0.34F, 0.31F};
    case RegionType::Wasteland:
        return {0.61F, 0.32F, 0.125F};
    case RegionType::Tundra:
        return {0.62F, 0.72F, 0.76F};
    case RegionType::Highlands:
        return {0.32F, 0.35F, 0.37F};
    case RegionType::Taiga:
        return {0.15F, 0.26F, 0.24F};
    case RegionType::Archipelago:
        return {0.69F, 0.56F, 0.31F};
    case RegionType::Sea:
        return {0.06F, 0.22F, 0.34F};
    }
    return {1.0F, 0.0F, 1.0F};
}

float road_distance(Road const &road, glm::vec2 point)
{
    float distance = std::numeric_limits<float>::max();
    for (std::size_t i = 1; i < road.points.size(); ++i) {
        auto const start = road.points[i - 1];
        auto const delta = road.points[i] - start;
        float const t =
            glm::clamp(glm::dot(point - start, delta) / glm::dot(delta, delta), 0.0F, 1.0F);
        distance = std::min(distance, glm::distance(point, start + t * delta));
    }
    return distance;
}

// Signed distance to the rectangle: negative inside, positive outside.
float patch_distance(GroundPatch const &patch, glm::vec2 point)
{
    auto const delta = glm::abs(point - (patch.bounds.min + patch.bounds.max) * 0.5F) -
                       (patch.bounds.max - patch.bounds.min) * 0.5F;
    return glm::length(glm::max(delta, glm::vec2{0.0F})) +
           std::min(std::max(delta.x, delta.y), 0.0F);
}

constexpr float terrain_side = Terrain::spacing * Terrain::brick_cells;
constexpr float slope_spacing = 1.F;
using Columns = std::map<std::pair<int, int>, std::set<int>>;

struct GroundPaint {
    std::vector<GroundPatch> patches;
    std::vector<Road const *> roads;
    std::vector<River const *> streams;
    Continent const &land;

    GroundPaint(Continent const &continent, GroundBounds bounds) : land(continent)
    {
        auto const center = (bounds.min + bounds.max) * 0.5F;
        auto const reach = glm::distance(center, bounds.max) + 1.2F;
        for (auto const &r : continent.rivers()) {
            if (glm::all(glm::greaterThan(glm::max(r.from, r.to) + r.radius + 6.F, bounds.min)) &&
                glm::all(glm::lessThan(glm::min(r.from, r.to) - r.radius - 6.F, bounds.max)))
                streams.push_back(&r);
        }
        for (auto const &patch : continent.patches())
            if (patch_distance(patch, center) < reach)
                patches.push_back(patch);
        for (auto const &road : continent.roads())
            if (road_distance(road, center) < reach + road.width * 0.5F)
                roads.push_back(&road);
    }

    glm::vec3 operator()(glm::vec2 point, float height, float up, RegionType region) const
    {
        auto color = terrain_color(region);
        float const meadow = ground_noise(point / 36.F, 4096);
        float const flecks = ground_noise(point / 7.F, 4096);
        float const dry = glm::smoothstep(0.24F, 0.78F, meadow * 0.7F + flecks * 0.3F);
        if (region == RegionType::Plain || region == RegionType::Forest)
            color *= glm::mix(glm::vec3{0.48F, 0.84F, 0.85F}, glm::vec3{1.65F, 1.18F, 0.72F}, dry);
        bool const arid = region == RegionType::Wasteland;
        bool const northern = region == RegionType::Highlands || region == RegionType::Tundra ||
                              region == RegionType::Taiga;
        if (arid)
            color = glm::mix(glm::vec3{0.51F, 0.17F, 0.045F}, glm::vec3{0.95F, 0.56F, 0.18F}, dry);
        if (region == RegionType::Archipelago)
            color = glm::mix(glm::vec3{0.92F, 0.75F, 0.41F}, glm::vec3{0.08F, 0.35F, 0.16F},
                             glm::smoothstep(0.F, 9.F, height + 4.F * (meadow - 0.5F)));
        float const rock = std::max(1.F - glm::smoothstep(0.64F, 0.96F, up),
                                    glm::smoothstep(23.F, 84.F, height + 10.F * (meadow - 0.5F)));
        auto const stone =
            arid
                ? glm::mix(glm::vec3{0.43F, 0.10F, 0.025F}, glm::vec3{0.86F, 0.36F, 0.09F},
                           0.5F + 0.5F * std::sin(height * 0.89F + meadow * 2.F))
                : glm::mix(glm::vec3{0.105F, 0.15F, 0.21F}, glm::vec3{0.36F, 0.39F, 0.41F}, flecks);
        color = glm::mix(color, stone, rock);
        // Tilted, discontinuous sediment bands on the gorge walls, moss
        // pockets on the shoulder and a narrow wet margin at the stream.
        float margin = 6.F;
        for (auto const *r : streams) {
            auto const axis = r->to - r->from;
            auto const t =
                std::clamp(glm::dot(point - r->from, axis) / glm::dot(axis, axis), 0.F, 1.F);
            margin = std::min(margin, glm::distance(point, r->from + t * axis) - r->radius);
        }
        if (margin < 6.F) {
            float const exposure = 1.F - glm::smoothstep(0.F, 6.F, margin);
            float const layer =
                std::sin(4.1F * height + .54F * point.x - .33F * point.y + flecks * 4.F);
            auto const shale = glm::mix(glm::vec3{.092F, .105F, .11F}, glm::vec3{.38F, .31F, .22F},
                                        glm::smoothstep(-1.F, 1.F, layer) * .58F + flecks * .38F);
            color = glm::mix(color, shale,
                             exposure * std::max(rock, 1.F - glm::smoothstep(-1.F, .6F, margin)));
            color *= .65F + .35F * glm::smoothstep(-1.6F, 1.F, margin);
        }
        float const snowline = northern ? 62.F : 115.F;
        color =
            glm::mix(color, glm::vec3{0.82F, 1.04F, 1.38F},
                     glm::smoothstep(snowline, snowline + 30.F, height + 24.F * (meadow - 0.5F)) *
                         glm::smoothstep(0.27F, 0.73F, up + 0.19F * (flecks - 0.5F)));
        float const noise = (ground_noise(point / 2.7F, 4096) - 0.5F) * 0.8F +
                            (ground_noise(point / 0.65F, 4096) - 0.5F) * 0.25F;
        auto paving_color = color;
        for (auto const &patch : patches) {
            float const coverage =
                1.0F - glm::smoothstep(-0.65F, 0.35F, patch_distance(patch, point) + noise);
            auto const patch_color = glm::mix(color_of(patch.surface), stone, rock);
            paving_color = glm::mix(paving_color, patch_color, coverage);
        }
        float coverage = 0.0F;
        float rut = 0.F;
        for (auto const *r : roads) {
            auto const &road = *r;
            float const width = std::min(0.9F, road.width * 0.15F);
            float const center = road_distance(road, point);
            float const distance = center - road.width * 0.5F;
            float const track =
                std::abs(center - std::min(0.85F, road.width * 0.21F) + noise * 0.32F);
            rut = std::max(rut, 1.F - glm::smoothstep(0.08F, 0.62F, track));
            coverage = std::max(
                coverage, 1.0F - glm::smoothstep(-width * 0.65F, width * 0.35F, distance + noise));
        }
        auto const dirt = glm::mix(color_of(ContinentSurface::Road),
                                   glm::vec3{0.25F, 0.155F, 0.08F}, rut * (0.86F - 0.42F * flecks));
        auto const trail = land.trail_sample(point);
        if (trail.w < 2.F) {
            auto const pavers =
                glm::mix(glm::vec3{.29F, .215F, .14F}, glm::vec3{.56F, .45F, .3F}, flecks);
            paving_color = glm::mix(paving_color, pavers,
                                    1 - glm::smoothstep(.9F, 1.7F, trail.w + noise * .55F));
        }
        return glm::mix(paving_color, dirt, coverage) * (0.88F + 0.24F * flecks);
    }
};

bool touches_relief(Continent const &continent, GroundBounds bounds)
{
    return continent.touches_trail(bounds) || continent.touches_river(bounds) ||
           std::ranges::any_of(continent.hills(), [&](auto const &h) {
               auto const end = h.end.value_or(h.center);
               return glm::all(glm::greaterThan(glm::max(h.center, end) + h.radius, bounds.min)) &&
                      glm::all(glm::lessThan(glm::min(h.center, end) - h.radius, bounds.max));
           });
}

void ground(Geometry &geometry, Continent const &continent, GroundBounds chunk,
            GroundPaint const &paint, Columns const &columns = {}, bool coarse = false)
{
    std::unordered_map<glm::vec3, std::uint32_t> shared;

    // Paint must not introduce arbitrary splits across a curved page.
    bool const hills = touches_relief(continent, chunk);
    std::array<std::vector<float>, 2> edges;
    for (int axis = 0; axis < 2; ++axis) {
        auto &values = edges[axis];
        values = {chunk.min[axis], chunk.max[axis]};
        auto add = [&](float value) {
            if (value > chunk.min[axis] && value < chunk.max[axis])
                values.push_back(value);
        };
        for (float value = continent.bounds().min[axis]; value < chunk.max[axis];
             value += continent.tile_size())
            add(value);
        for (auto const &[column, levels] : columns) {
            float const edge =
                static_cast<float>(axis == 0 ? column.first : column.second) * terrain_side;
            add(edge);
            add(edge + terrain_side);
        }
        if (!coarse && !hills)
            for (auto const &patch : paint.patches) {
                if (glm::any(glm::lessThanEqual(patch.bounds.max, chunk.min)) ||
                    glm::any(glm::greaterThanEqual(patch.bounds.min, chunk.max)))
                    continue;
                add(patch.bounds.min[axis]);
                add(patch.bounds.max[axis]);
            }
        std::ranges::sort(values);
        values.erase(std::unique(values.begin(), values.end()), values.end());
    }
    for (std::size_t z = 1; z < edges[1].size(); ++z) {
        for (std::size_t x = 1; x < edges[0].size(); ++x) {
            glm::vec2 const min{edges[0][x - 1], edges[1][z - 1]};
            glm::vec2 const max{edges[0][x], edges[1][z]};
            glm::vec2 const center = (min + max) * 0.5F;
            auto const column = glm::ivec2(glm::floor(center / terrain_side));
            if (columns.contains({column.x, column.y}))
                continue;
            auto const region = continent.region_at(center)->type;

            auto vertex = [&](glm::vec2 point) {
                auto [entry, inserted] =
                    shared.try_emplace(glm::vec3(point, static_cast<float>(region)),
                                       static_cast<std::uint32_t>(geometry.vertices.size()));
                if (inserted) {
                    auto const sample = continent.exterior(point).value();
                    geometry.terrain_vertex({point.x, sample.height, point.y}, sample.normal,
                                            paint(point, sample.height, sample.normal.y, region));
                }
                return entry->second;
            };
            bool const curved = hills && touches_relief(continent, {min, max});
            auto emit = [&](this auto const &self, glm::vec2 lo, glm::vec2 hi) -> void {
                auto const middle = (lo + hi) * 0.5F;
                float const size = std::max(hi.x - lo.x, hi.y - lo.y);
                if (!coarse && !curved && size > 0.5F) {
                    float const reach = glm::distance(lo, hi) * 0.5F + 1.2F;
                    bool const road_edge = std::ranges::any_of(paint.roads, [&](auto const *r) {
                        auto const distance = road_distance(*r, middle);
                        return distance < 1.5F + size * 0.71F ||
                               (size > 1 && std::abs(distance - r->width * 0.5F) < reach);
                    });
                    if (road_edge || std::ranges::any_of(paint.patches, [&](auto const &patch) {
                            return std::abs(patch_distance(patch, middle)) < reach;
                        })) {
                        self(lo, middle);
                        self({middle.x, lo.y}, {hi.x, middle.y});
                        self(middle, hi);
                        self({lo.x, middle.y}, {middle.x, hi.y});
                        return;
                    }
                }
                std::array points{glm::vec2{lo.x, hi.y}, hi, glm::vec2{hi.x, lo.y}, lo};
                // Connect a coarse cell to the fine border without splitting
                // its interior edges. Either neighbour can stream in first.
                if (coarse && curved && size > slope_spacing &&
                    (lo.x == chunk.min.x || lo.y == chunk.min.y || hi.x == chunk.max.x ||
                     hi.y == chunk.max.y)) {
                    auto const pivot = vertex(middle);
                    auto prev = vertex(lo);
                    auto from = lo;
                    for (auto to : points) {
                        int const axis = from.x == to.x ? 0 : 1;
                        bool const border =
                            from[axis] == chunk.min[axis] || from[axis] == chunk.max[axis];
                        int const parts = border ? static_cast<int>(std::ceil(
                                                       glm::distance(from, to) / slope_spacing))
                                                 : 1;
                        for (int i = 1; i <= parts; ++i) {
                            auto const next =
                                vertex(glm::mix(from, to, static_cast<float>(i) / parts));
                            geometry.indices.insert(geometry.indices.end(), {pivot, prev, next});
                            prev = next;
                        }
                        from = to;
                    }
                    return;
                }
                auto const a = vertex(points[0]), b = vertex(points[1]), c = vertex(points[2]),
                           d = vertex(lo);
                geometry.indices.insert(geometry.indices.end(), {a, b, c, a, c, d});
            };
            if (!curved) {
                emit(min, max);
                continue;
            }
            // Tile, page and Brick edges all lie on the same metre lattice.
            float const spacing =
                coarse && !continent.touches_river({min, max}) ? 4.F : slope_spacing;
            for (float v = min.y; v < max.y; v += spacing)
                for (float u = min.x; u < max.x; u += spacing)
                    emit({u, v}, glm::min(max, glm::vec2{u, v} + spacing));
        }
    }
}

std::optional<GroundSample> decoration_ground(Continent const &continent, glm::vec2 point,
                                              float building_margin)
{
    auto const *region = continent.region_at(point);
    auto const sample = continent.exterior(point);
    auto const *place = continent.location_at(point);
    if (!region || (region->type != RegionType::Plain && region->type != RegionType::Forest) ||
        !sample || sample->normal.y < 0.85F || (place && place->type != LocationType::Village))
        return std::nullopt;
    bool const occupied = std::ranges::any_of(continent.blocks(),
                                              [&](auto const &block) {
                                                  return point.x >= block.min.x - building_margin &&
                                                         point.x <= block.max.x + building_margin &&
                                                         point.y >= block.min.z - building_margin &&
                                                         point.y <= block.max.z + building_margin;
                                              }) ||
                          std::ranges::any_of(continent.patches(), [&](auto const &patch) {
                              return patch.surface != ContinentSurface::Grass &&
                                     glm::all(glm::greaterThanEqual(point, patch.bounds.min)) &&
                                     glm::all(glm::lessThanEqual(point, patch.bounds.max));
                          });
    return occupied ? std::nullopt : sample;
}

// Four staggered strips of ripe and green grain on the inside of Harvest Bend.
// Root each tuft on the field, with short rows and gaps for the irrigation ditches.
void mill_fields(Geometry &geometry, Continent const &continent, GroundBounds chunk)
{
    if (!continent.anchors().contains("MillWheel"))
        return;
    for (int strip = 0; strip < 4; ++strip) {
        auto const origin = glm::vec2{-26.F + strip * 4.55F, 59.5F + float(strip % 2)};
        if (glm::any(glm::lessThan(origin, chunk.min)) ||
            glm::any(glm::greaterThanEqual(origin, chunk.max)))
            continue;
        auto const shade = strip == 1 || strip == 3 ? glm::vec3{0.39F, 0.49F, 0.105F}
                                                    : glm::vec3{0.88F, 0.55F, 0.12F};
        float const length = strip == 0 ? 10.F : 8.F;
        for (int row = 0; row < 8; ++row) {
            glm::vec3 base{origin.x + row * .49F, 0.02F, origin.y};
            geometry.box(base, base + glm::vec3{.38F, .09F, length}, glm::vec3{.19F, .10F, .046F});
            for (float z = 0; z < length; z += .19F) {
                float const r = ground_noise(glm::vec2{base.x, z} * 3.75F, 4096);
                auto root = base + glm::vec3{.12F + .14F * r, .09F, z};
                auto head = root + glm::vec3{.07F, .33F + r * .26F, .04F};
                for (auto edge : {glm::vec3{.13F, 0, 0}, glm::vec3{0, 0, .13F}}) {
                    geometry.triangle(root - edge, root + edge, head, shade * (.55F + .4F * r),
                                      true);
                    geometry.triangle(head - edge * .46F, head + edge * .46F,
                                      head + glm::vec3{.04F, .19F, 0}, shade * 1.17F, true);
                }
            }
        }
        for (int k = 0; k <= 4; ++k) {
            auto const foot = glm::vec3{origin.x - .24F, -.03F, origin.y + length * k / 4.F};
            geometry.box(foot, foot + glm::vec3{.14F, .82F, .14F},
                         color_of(ContinentSurface::Wood));
        }
        for (float h : {.32F, .61F}) {
            auto const rail = glm::vec3{origin.x - .24F, h, origin.y};
            geometry.box(rail, rail + glm::vec3{.1F, .07F, length},
                         color_of(ContinentSurface::Wood));
        }
    }
}

// Silhouettes are batched with the landscape. Harvestable trees belong to the save.
void wild_landscape(Geometry &geometry, Continent const &continent, GroundBounds chunk)
{
    // Densely spaced, shorter pines on the sheltered sides of alpine streams.
    bool const watershed = continent.touches_river({chunk.min - 18.F, chunk.max + 18.F});
    float const spacing = watershed ? 3.2F : 8.F;
    for (float z = chunk.min.y; z < chunk.max.y; z += spacing)
        for (float x = chunk.min.x; x < chunk.max.x; x += spacing) {
            glm::vec2 const cell{x / spacing, z / spacing};
            float const a = ground_noise(cell, 4096);
            float const b = ground_noise(cell + glm::vec2{17, 113}, 4096);
            glm::vec2 const p = glm::vec2{x, z} + (0.08F + glm::vec2{a, b} * 0.84F) * spacing;
            auto const *region = continent.region_at(p);
            if (!region)
                continue;
            auto const type = region->type;
            bool alpine = false;
            float bank_distance = std::numeric_limits<float>::max();
            if (watershed && type == RegionType::Plain) {
                for (auto const &r : continent.rivers()) {
                    auto const axis = r.to - r.from;
                    auto const t =
                        std::clamp(glm::dot(p - r.from, axis) / glm::dot(axis, axis), 0.F, 1.F);
                    auto const distance = glm::distance(p, r.from + t * axis);
                    alpine |= r.elevations.x > 0 && distance < 18.F;
                    bank_distance = std::min(bank_distance, distance - r.radius);
                }
            }
            bool const pine = type == RegionType::Taiga || alpine;
            bool const dry = type == RegionType::Wasteland;
            bool const island = type == RegionType::Archipelago;
            if (!pine && !dry && !island && type != RegionType::Forest)
                continue;
            float const seed = ground_noise(cell + glm::vec2{251, 41}, 4096);
            float const cover = ground_noise(p / (alpine ? 9.F : 57.F), 4096);
            float const density = dry ? 0.1F : island ? 0.32F : 1.35F;
            if ((!alpine && seed > density * cover) || continent.location_at(p) ||
                continent.road_at(p))
                continue;
            auto const sample = continent.exterior(p);
            if (!sample || sample->height < 0 || sample->height > 105.F ||
                continent.trail_sample(p).w < 2.F)
                continue;
            glm::vec3 const base{p.x, sample->height, p.y};
            glm::vec3 const up{0, 1, 0};
            if (alpine) {
                // Broken, partly embedded slabs on the banks and steeper faces.
                if (bank_distance < 0.95F || sample->normal.y < 0.68F || seed > density * cover) {
                    if (bank_distance < -0.75F || (seed < 0.35F && bank_distance > 1))
                        continue;
                    auto const n = sample->normal;
                    auto const along = glm::normalize(glm::cross(n, glm::vec3{a, 0, 1}));
                    auto const across = glm::cross(along, n);
                    auto const tint = glm::mix(glm::vec3{0.065F, 0.083F, 0.095F},
                                               glm::vec3{0.21F, 0.19F, 0.15F}, b);
                    for (int piece = 0; piece < 3; ++piece) {
                        float const size = (.24F + .65F * seed) / (1 + piece);
                        auto const origin = base + along * (piece == 0   ? 0.F
                                                            : piece == 1 ? size * 2.F
                                                                         : -size * 3.3F);
                        auto rim = [&](int j, float ring) {
                            float const theta =
                                (j % 7) * 2.F * std::numbers::pi_v<float> / 7.F + 6.F * a;
                            float const r = size * (1.25F - 0.65F * ring +
                                                    0.24F * std::sin(theta * 3.F + piece));
                            return origin + along * (r * std::cos(theta)) +
                                   across * (r * .72F * std::sin(theta)) +
                                   n * size *
                                       (-.48F + ring * (.74F + .17F * std::cos(theta + piece)));
                        };
                        for (int j = 0; j < 7; ++j) {
                            auto const left = rim(j, 1), right = rim(j + 1, 1);
                            geometry.triangle(origin + n * (0.42F * size), right, left,
                                              tint * 1.15F);
                            geometry.triangle(left, right, rim(j, 0), tint);
                            geometry.triangle(rim(j, 0), right, rim(j + 1, 0), tint * .82F);
                        }
                    }
                    continue;
                }
                // Whorls taper upward. Stagger and droop individual boughs so
                // the treeline stays open between groups of needles.
                float const height = 1.7F + b * 4.5F;
                float const width = height * 0.018F;
                geometry.box(base - glm::vec3{width, 0.65F, width},
                             base + glm::vec3{width, height * .86F, width},
                             glm::vec3{0.14F, 0.085F, 0.045F});
                auto const needles = glm::mix(glm::vec3{0.018F, 0.076F, 0.05F},
                                              glm::vec3{0.11F, 0.19F, 0.052F}, a * a);
                for (int tier = 0; tier < 8; ++tier) {
                    auto const center = base + up * height * (0.2F + tier * 0.092F);
                    float const reach = height * (0.21F - tier * 0.022F);
                    for (int j = 0; j < 9; ++j) {
                        float const theta =
                            6.F * a + 2.4F * tier + 2.F * std::numbers::pi_v<float> * j / 9.F;
                        auto const out = glm::vec3{std::cos(theta), 0, std::sin(theta)};
                        auto const side = glm::cross(up, out);
                        float const leaf = 0.85F + 0.2F * std::sin(theta * 4.F + seed * 27.F);
                        auto const tip =
                            center + reach * (out * leaf - up * (0.15F + 0.15F * leaf));
                        auto const neck = center + out * (reach * 0.55F);
                        auto const top = center + up * (height * 0.17F);
                        auto const color = needles * (0.6F + tier * 0.075F) * leaf;
                        for (float sign : {-1.F, 1.F}) {
                            auto const wing = neck + sign * side * (reach * 0.37F);
                            geometry.triangle(top, sign > 0 ? tip : wing, sign > 0 ? wing : tip,
                                              color, true);
                        }
                    }
                }
                continue;
            }
            if (sample->normal.y < 0.8F)
                continue;
            float const height = dry ? 0.6F + b * 2.8F
                                     : (pine     ? 9.F
                                        : island ? 4.F
                                                 : 6.F) +
                                           b * 6.F;
            if (!dry)
                geometry.box(base - glm::vec3{.21F, .45F, .21F},
                             base + glm::vec3{.21F, height * .62F, .21F},
                             color_of(ContinentSurface::Wood));
            auto const shade = dry    ? glm::vec3{0.42F, 0.18F, 0.08F}
                               : pine ? glm::vec3{0.035F, 0.13F, 0.105F}
                                      : glm::mix(glm::vec3{0.045F, 0.17F, 0.065F},
                                                 glm::vec3{0.34F, 0.46F, 0.075F}, a * a);
            for (int layer = 0; layer < (dry ? 1 : 2); ++layer) {
                float const radius = height * (dry    ? 0.84F
                                               : pine ? 0.23F - layer * 0.055F
                                                      : 0.37F - layer * 0.07F);
                auto const branch = pine || dry ? glm::vec3{0}
                                                : glm::vec3{a - 0.5F, 0.21F, b - 0.5F} * height *
                                                      0.53F * float(layer);
                auto const center = base + branch +
                                    up * height *
                                        (dry    ? 0.28F
                                         : pine ? 0.25F + layer * 0.27F
                                                : 0.58F);
                auto const top = base + branch +
                                 up * height *
                                     (pine && !layer ? 0.78F
                                      : dry          ? 0.58F
                                                     : 1.F);
                auto const bottom =
                    dry ? base - up * height : center - up * height * (pine ? 0.06F : 0.27F);
                auto rim = [&](int i) {
                    float const angle = a * 6.F + (i % 6) * std::numbers::pi_v<float> / 3.F;
                    return center + glm::vec3{std::cos(angle), 0.16F * std::sin(3 * angle),
                                              std::sin(angle)} *
                                        radius;
                };
                for (int i = 0; i < 6; ++i) {
                    auto const left = rim(i), right = rim(i + 1);
                    geometry.triangle(top, right, left,
                                      shade * (0.85F + 0.35F * cover + layer * 0.25F));
                    geometry.triangle(bottom, left, right, shade * 0.58F);
                }
            }
        }
}

void roadside_details(Geometry &geometry, Continent const &continent, GroundBounds chunk)
{
    for (auto const &road : continent.roads()) {
        for (std::size_t segment = 1; segment < road.points.size(); ++segment) {
            auto const start = road.points[segment - 1];
            auto const end = road.points[segment];
            constexpr float verge_width = 7.0F;
            float const margin = road.width * 0.5F + verge_width;
            if (glm::any(glm::lessThan(glm::max(start, end) + margin, chunk.min)) ||
                glm::any(glm::greaterThan(glm::min(start, end) - margin, chunk.max)))
                continue;
            auto const direction = glm::normalize(end - start);
            glm::vec2 const side_direction{-direction.y, direction.x};
            int const count = static_cast<int>(std::ceil(glm::distance(start, end) / 1.4F));
            for (int step = 0; step < count; ++step) {
                auto const center = glm::mix(start, end, (step + 0.5F) / count);
                for (float side : {-1.0F, 1.0F}) {
                    auto const seed = center + side_direction * (side * 17.0F);
                    float const scatter = ground_noise(seed * 3.17F, 4096);
                    float const variation = ground_noise(seed * 7.31F, 4096);
                    bool const stone = variation < 0.3F;
                    if (!stone || step % 2 != 0)
                        continue;
                    float const offset = 1.5F + scatter * 4.0F;
                    auto const point = center + direction * ((scatter - 0.5F) * 1.8F) +
                                       side_direction * side * (road.width * 0.5F + offset);
                    if (glm::any(glm::lessThan(point, chunk.min)) ||
                        glm::any(glm::greaterThanEqual(point, chunk.max)))
                        continue;
                    auto const sample = decoration_ground(continent, point, 0.6F);
                    if (!sample || std::ranges::any_of(continent.roads(), [&](auto const &r) {
                            return road_distance(r, point) < r.width * 0.5F + 0.9F;
                        }))
                        continue;
                    glm::vec3 const base{point.x, sample->height - 0.025F, point.y};
                    if (stone) {
                        // A partly buried, asymmetric six-sided stone; no extra collider.
                        float const radius = 0.07F + scatter * 0.15F;
                        float const height = radius * (0.35F + variation);
                        glm::vec3 const top = base + glm::vec3{radius * 0.15F, height, 0};
                        glm::vec3 const bottom = base - glm::vec3{0, 0.06F, 0};
                        for (int face = 0; face < 6; ++face) {
                            float const a = (face / 6.0F + scatter) * 2 * std::numbers::pi_v<float>;
                            float const b =
                                ((face + 1) / 6.0F + scatter) * 2 * std::numbers::pi_v<float>;
                            auto lower = [&](float angle) {
                                return base + glm::vec3{std::cos(angle) * radius, height * 0.2F,
                                                        std::sin(angle) * radius * 0.75F};
                            };
                            auto upper = [&](float angle) {
                                return base +
                                       glm::vec3{std::cos(angle) * radius * 0.58F,
                                                 height *
                                                     (0.72F + 0.12F * std::sin(angle + scatter)),
                                                 std::sin(angle) * radius * 0.48F};
                            };
                            auto const color = glm::mix(glm::vec3{0.21F, 0.23F, 0.20F},
                                                        glm::vec3{0.42F, 0.36F, 0.27F}, scatter);
                            geometry.triangle(top, upper(b), upper(a), color);
                            geometry.triangle(lower(a), upper(a), upper(b), color);
                            geometry.triangle(lower(a), upper(b), lower(b), color);
                            geometry.triangle(bottom, lower(a), lower(b), color * 0.8F);
                        }
                    }
                }
            }
        }
    }
}

void ground_grass(std::array<Geometry, 8> &grass, Continent const &continent, GroundBounds chunk,
                  bool streamed)
{
    // Use a broad grid across all natural ground and retain fine sampling by roads.
    auto emit = [&](glm::vec2 point, glm::vec2 cell, float random, float variation,
                    float edge_distance, int blade_count) {
        // The same world-space fields drive coverage and colour across page boundaries.
        float const meadow = ground_noise(point / 36.F, 4096);
        float const patch = ground_noise(point / 2.6F + glm::vec2{91, 27}, 4096);
        float const detail = ground_noise(point * 1.7F, 4096);
        float const growth = glm::smoothstep(0.23F, 0.76F, 0.68F * patch + 0.32F * detail);
        if (ground_noise(cell + glm::vec2{133, 311}, 4096) > 0.23F + 0.77F * growth)
            return;
        auto const sample = decoration_ground(continent, point, 0.4F);
        if (!sample)
            return;
        int const group =
            std::min(7, static_cast<int>(ground_noise(cell + glm::vec2{317, 691}, 4096) * 8.0F));
        auto &tuft = grass[group];
        bool const edge = edge_distance < 0.65F;
        glm::vec3 const base{point.x, sample->height - 0.025F, point.y};
        float const dry = glm::smoothstep(
            0.28F, 0.78F, 0.47F * meadow + 0.33F * (1.F - growth) + 0.20F * variation);
        auto const leaf =
            glm::mix(glm::vec3{0.115F, 0.255F, 0.046F}, glm::vec3{0.44F, 0.365F, 0.103F}, dry);
        float const sweep = ground_noise(point / 4.F, 4096) * 2 * std::numbers::pi_v<float>;
        glm::vec3 const drift{std::cos(sweep), 0, std::sin(sweep)};
        int const count = 2 + static_cast<int>(blade_count * (0.35F + growth * 0.8F));
        for (int blade = 0; blade < count; ++blade) {
            auto const seed = cell + glm::vec2{blade * 3.1F, blade * 7.7F};
            float const shape = ground_noise(seed + glm::vec2{63, 19}, 4096);
            float const tone = ground_noise(seed + glm::vec2{17, 113}, 4096);
            float const angle =
                (blade * 0.382F + random + shape * 0.15F) * 2 * std::numbers::pi_v<float>;
            glm::vec3 const radial{std::cos(angle), 0, std::sin(angle)};
            glm::vec3 const across{-radial.z, 0, radial.x};
            float const spread = std::sqrt((blade + 0.5F) / count);
            float const height = (edge ? 0.16F : 0.21F + 0.25F * growth) * (0.62F + 0.55F * shape) *
                                 (1.15F - 0.35F * spread);
            auto root = base + radial * (spread * (0.08F + variation * 0.10F));
            root.y -= glm::dot(root - base, sample->normal) / sample->normal.y;
            auto const lean = radial * (0.14F + spread * 0.61F) + drift * 0.27F;
            auto const middle = root + height * (glm::vec3{0, 0.60F, 0} + lean * 0.23F);
            auto const tip = root + height * (glm::vec3{0, 1, 0} + lean);
            auto const width = across * (0.012F + 0.012F * tone);
            auto const color = leaf * (0.78F + 0.42F * tone);
            auto const normal = glm::normalize(sample->normal + radial * 0.64F);
            auto const first = static_cast<std::uint32_t>(tuft.vertices.size());
            auto add = [&](glm::vec3 p, glm::vec3 tint) {
                tuft.vertices.push_back({p - tuft.origin, normal, tint, {0, 0}});
            };
            add(root - width, color * 0.38F);
            add(root + width, color * 0.38F);
            add(middle + width * 0.64F, color);
            add(middle - width * 0.64F, color);
            add(tip, color * glm::vec3{1.95F, 1.66F, 1.20F});
            // Both faces share upward foliage normals and the same continuous colour gradient.
            for (auto i : {0U, 1U, 2U, 0U, 2U, 3U, 3U, 2U, 4U, 2U, 1U, 0U, 3U, 2U, 0U, 4U, 2U, 3U})
                tuft.indices.push_back(first + i);
            if (blade == 0 && !edge && variation < 0.17F &&
                ground_noise(point / 3.F, 4096) > 0.59F) {
                auto const petals = meadow < 0.45F ? glm::vec3{0.52F, 0.32F, 0.86F}
                                                   : glm::vec3{0.98F, 0.88F, 0.59F};
                for (int i = 0; i < 5; ++i) {
                    float const theta = i * (2.F * std::numbers::pi_v<float> / 5.F);
                    glm::vec3 const radial{std::cos(theta), 0, std::sin(theta)};
                    auto const rim = tip + radial * 0.055F + glm::vec3{0, 0.025F, 0};
                    auto const side = glm::vec3{-radial.z, 0, radial.x} * 0.027F;
                    tuft.triangle(tip, rim + side, rim - side, petals, true);
                }
            }
        }
    };

    float const broad_spacing = streamed ? 1.65F : 12.F;
    for (int z = static_cast<int>(std::floor(chunk.min.y / broad_spacing));
         z < std::ceil(chunk.max.y / broad_spacing); ++z)
        for (int x = static_cast<int>(std::floor(chunk.min.x / broad_spacing));
             x < std::ceil(chunk.max.x / broad_spacing); ++x) {
            glm::vec2 const cell{static_cast<float>(x), static_cast<float>(z)};
            float const random = ground_noise(cell, 4096);
            float const variation = ground_noise(cell + glm::vec2{71, 197}, 4096);
            glm::vec2 const point =
                (cell + glm::vec2{0.04F + random * 0.92F, 0.04F + variation * 0.92F}) *
                broad_spacing;
            if (glm::any(glm::lessThan(point, chunk.min)) ||
                glm::any(glm::greaterThanEqual(point, chunk.max)) ||
                ground_noise(point / 4.0F, 4096) < 0.25F)
                continue;
            float edge_distance = std::numeric_limits<float>::max();
            for (auto const &road : continent.roads())
                edge_distance =
                    std::min(edge_distance, road_distance(road, point) - road.width * 0.5F);
            if (edge_distance <= 10.0F)
                continue;
            emit(point, cell, random, variation, edge_distance, 3);
        }

    float const spacing = streamed ? 0.32F : 0.6F;
    constexpr float verge_width = 10.0F;
    std::set<std::pair<int, int>> cells;
    for (auto const &road : continent.roads()) {
        float const margin = road.width * 0.5F + verge_width;
        for (std::size_t i = 1; i < road.points.size(); ++i) {
            auto const lo =
                glm::max(chunk.min, glm::min(road.points[i - 1], road.points[i]) - margin);
            auto const hi =
                glm::min(chunk.max, glm::max(road.points[i - 1], road.points[i]) + margin);
            for (int z = static_cast<int>(std::floor(lo.y / spacing));
                 z < std::ceil(hi.y / spacing); ++z)
                for (int x = static_cast<int>(std::floor(lo.x / spacing));
                     x < std::ceil(hi.x / spacing); ++x)
                    cells.emplace(x, z);
        }
    }
    for (auto const [x, z] : cells) {
        glm::vec2 const cell{static_cast<float>(x), static_cast<float>(z)};
        float const random = ground_noise(cell, 4096);
        float const variation = ground_noise(cell + glm::vec2{71, 197}, 4096);
        glm::vec2 const point =
            (cell + glm::vec2{0.04F + random * 0.92F, 0.04F + variation * 0.92F}) * spacing;
        if (glm::any(glm::lessThan(point, chunk.min)) ||
            glm::any(glm::greaterThanEqual(point, chunk.max)))
            continue;
        float edge_distance = std::numeric_limits<float>::max();
        for (auto const &road : continent.roads())
            edge_distance = std::min(edge_distance, road_distance(road, point) - road.width * 0.5F);
        if (edge_distance < -0.35F || edge_distance > verge_width ||
            random > glm::clamp((verge_width - edge_distance) / 3.0F, 0.0F, 1.0F) ||
            ground_noise(point / 4.0F, 4096) < 0.25F)
            continue;
        emit(point, cell, random, variation, edge_distance, 7);
    }
}

struct SurfaceArea {
    std::vector<glm::ivec3> active;
    std::set<std::pair<int, int>> detailed;

    explicit SurfaceArea(Continent const &continent)
    {
        for (auto const &r : continent.rivers()) {
            auto const lo =
                glm::ivec2(glm::floor((glm::min(r.from, r.to) - r.radius) / terrain_side));
            auto const hi =
                glm::ivec2(glm::floor((glm::max(r.from, r.to) + r.radius) / terrain_side));
            for (int x = lo.x; x <= hi.x; ++x)
                for (int z = lo.y; z <= hi.y; ++z) {
                    // A narrow gully can cross a brick without touching its
                    // corners. Cover every exterior level it crosses, not just y=0.
                    glm::ivec2 const base = glm::ivec2{x, z} * Terrain::brick_cells;
                    float low = std::numeric_limits<float>::max(), high = -low;
                    for (int u = 0; u <= Terrain::brick_cells; ++u)
                        for (int v = 0; v <= Terrain::brick_cells; ++v) {
                            float const y = Terrain::relief(
                                continent, glm::vec2(base + glm::ivec2{u, v}) * Terrain::spacing);
                            low = std::min(low, y);
                            high = std::max(high, y);
                        }
                    for (int y = int(std::floor((low - Terrain::spacing) / terrain_side));
                         y <= int(std::floor(high / terrain_side)); ++y)
                        active.push_back(glm::ivec3(x, y, z) * Terrain::brick_cells);
                }
        }
        for (auto const &t : continent.tunnels()) {
            float const margin = t.radius + Terrain::tunnel_blend + Terrain::spacing;
            auto const lo =
                glm::ivec3(glm::floor((glm::min(t.from, t.to) - margin) / terrain_side));
            auto const hi =
                glm::ivec3(glm::floor((glm::max(t.from, t.to) + margin) / terrain_side));
            for (int x = lo.x; x <= hi.x; ++x)
                for (int z = lo.z; z <= hi.z; ++z)
                    for (int y = lo.y; y <= hi.y; ++y) {
                        active.push_back(glm::ivec3(x, y, z) * Terrain::brick_cells);
                    }
        }

        for (auto p : active)
            detailed.emplace(p.x / Terrain::brick_cells, p.z / Terrain::brick_cells);
    }
};

bool contains_brick(GroundBounds batch, glm::ivec3 c)
{
    glm::vec2 const origin = glm::vec2(c.x, c.z) * Terrain::spacing;
    return glm::all(glm::greaterThanEqual(origin, batch.min)) &&
           glm::all(glm::lessThan(origin, batch.max));
}

Geometry detailed_ground(Continent const &continent, Terrain const &terrain, GroundBounds batch,
                         SurfaceArea const &area)
{
    Columns columns;
    for (auto c : area.active)
        if (contains_brick(batch, c)) {
            auto const cell = c / Terrain::brick_cells;
            columns[{cell.x, cell.z}].insert(cell.y);
        }
    Geometry geometry{.origin = {batch.min.x, 0, batch.min.y}, .vertices = {}, .indices = {}};
    GroundPaint const paint{continent, {batch.min, batch.max}};
    ground(geometry, continent, {batch.min, batch.max}, paint, columns);
    std::unordered_map<glm::vec3, std::uint32_t> shared;
    for (auto &[key, levels] : columns) {
        glm::vec2 const base = glm::vec2(key.first, key.second) * terrain_side;
        // Include the exterior in this column, even for deep edits.
        for (int corner = 0; corner < 4; ++corner) {
            auto const p = base + glm::vec2(corner & 1, corner >> 1) * terrain_side;
            auto const sample = continent.exterior(p);
            if (!sample)
                continue;
            levels.insert(
                static_cast<int>(std::floor((sample->height - Terrain::spacing) / terrain_side)));
            levels.insert(static_cast<int>(std::floor(sample->height / terrain_side)));
        }
        auto const *region = continent.region_at(base + terrain_side * 0.5F);
        if (!region)
            continue;

        // The outermost column shares an unedited edge with the coarser
        // slope. Keep all intermediate edge vertices on that same segment.
        auto stitch = [&](glm::vec3 p) {
            glm::vec2 const point{p.x, p.z};
            for (int axis = 0; axis < 2; ++axis) {
                int const side = point[axis] == base[axis]                  ? -1
                                 : point[axis] == base[axis] + terrain_side ? 1
                                                                            : 0;
                if (!side || area.detailed.contains({key.first + (axis == 0 ? side : 0),
                                                     key.second + (axis == 1 ? side : 0)}))
                    continue;
                auto lo = point;
                lo[1 - axis] = std::floor(point[1 - axis] / slope_spacing) * slope_spacing;
                auto hi = lo;
                hi[1 - axis] += slope_spacing;
                p.y = glm::mix(Terrain::relief(continent, lo), Terrain::relief(continent, hi),
                               (point[1 - axis] - lo[1 - axis]) / slope_spacing);
                break;
            }
            return p;
        };
        for (int level : levels) {
            auto const first_cell = glm::ivec3(key.first, level, key.second) * Terrain::brick_cells;
            for (auto const &[a, b, c] :
                 terrain.surface_cells(continent, first_cell, first_cell + Terrain::brick_cells)) {
                for (auto p : {a, b, c}) {
                    auto [entry, inserted] =
                        shared.try_emplace(p, static_cast<std::uint32_t>(geometry.vertices.size()));
                    geometry.indices.push_back(entry->second);
                    if (!inserted)
                        continue;
                    auto const smooth = terrain.surface_normal(continent, p);
                    auto const point = glm::vec2(p.x, p.z);
                    float const depth = Terrain::relief(continent, point) - p.y;
                    auto const shade =
                        glm::mix(paint(point, p.y, smooth.y, region->type),
                                 glm::vec3(0.33F, 0.29F, 0.23F), glm::smoothstep(0.F, 0.5F, depth));
                    geometry.terrain_vertex(stitch(p), smooth, shade);
                }
            }
        }
    }
    return geometry;
}

struct StreamPage {
    std::size_t index;
    bool detail;
    glm::vec3 origin;
    std::unique_ptr<scene::GpuModel> ground;
    std::array<std::unique_ptr<scene::GpuModel>, 8> grass{};
};

// The worker owns the recording pool. Only the render thread submits to the queue.
// Once submitted, the batch retains staging and the assets replaced in the scene.
struct PageUpload {
    vk::raii::CommandPool pool;
    vk::raii::CommandBuffers commands;
    vk::raii::Fence fence;
    std::vector<GpuBuffer> staging;
    std::vector<StreamPage> pages;

    explicit PageUpload(Device const &device)
        : pool(device.raii(), {.flags = vk::CommandPoolCreateFlagBits::eTransient,
                               .queueFamilyIndex = device.queue_family()}),
          commands(device.raii(), {.commandPool = *pool,
                                   .level = vk::CommandBufferLevel::ePrimary,
                                   .commandBufferCount = 1}),
          fence(device.raii(), vk::FenceCreateInfo{})
    {
    }
};

} // namespace

struct ContinentView::Stream {
    struct Grass {
        std::unique_ptr<scene::GpuModel> asset;
        scene::Model *placement;
        int level;
    };

    std::map<std::size_t, std::vector<Grass>> resident;
    int density = 4;
    static constexpr int flock_count = 4;
    static constexpr int birds_per_flock = 5;

    enum Species { Sheep, Deer, Goat };

    static constexpr int herd_size = 4;
    static constexpr std::array leg_length{0.48F, 0.79F, 0.58F};
    std::array<std::size_t, 3> herds{};
    std::size_t first_wing = 0;
    std::optional<std::size_t> wheel;
    float wheel_angle = 0;
    float flight_time = 0;
    std::optional<glm::vec2> settled;

    // River and tunnel bounds only depend on the immutable map. A shovel
    // stroke must not resample the entire watershed.
    explicit Stream(Continent const &land) : natural(land) {}

    SurfaceArea const natural;
    std::shared_ptr<SurfaceArea const> area;
    Terrain source;
    std::future<std::unique_ptr<PageUpload>> job;
    std::unique_ptr<PageUpload> submitted;
};

ContinentView::~ContinentView()
{
    if (stream_ && stream_->submitted)
        (void)device_->raii().waitForFences(*stream_->submitted->fence, vk::True,
                                            std::numeric_limits<std::uint64_t>::max());
}

ContinentView::ContinentView(Device const &device, GpuTexture const &texture,
                             Continent const &continent, std::optional<glm::vec3> observer)
    : device_(&device), continent_(&continent),
      material_(MaterialInfo{.parameters = {.metallic_factor = 0.0F, .roughness_factor = 0.8F},
                             .base_color = {.texture = &texture}})
{
    if (observer)
        stream_ = std::make_unique<Stream>(continent);
    // Store two independent erosion masks in unused MR channels. The shader
    // samples them at larger world scales than the gravel and soil relief.
    constexpr int size = 512;
    std::array<std::vector<std::uint8_t>, 3> pixels;
    for (auto &map : pixels)
        map.resize(size * size * 4);
    std::vector<float> heights(size * size);
    auto index = [](int x, int y) { return ((y + size) % size) * size + (x + size) % size; };
    auto byte = [](float value) {
        return static_cast<std::uint8_t>(std::lround(glm::clamp(value, 0.F, 1.F) * 255.F));
    };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            glm::vec2 const uv = glm::vec2{x, y} / float(size);
            auto const grain = ground_noise(uv * 256.F, 256);
            auto const grit = ground_noise(uv * 117.F, 117);
            auto const aggregate = ground_noise(uv * 39.F, 39);
            auto const clods = ground_noise(uv * 13.F, 13);
            auto const wash = ground_noise(uv * 5.F, 5);
            float const soil = 0.37F * clods + 0.31F * aggregate + 0.19F * grit + 0.13F * grain;
            float const cracks =
                1.F -
                glm::smoothstep(0.015F, 0.07F, std::abs(aggregate + 0.18F * (grit - 0.5F) - 0.47F));
            float const value = 0.53F + 0.53F * soil + 0.14F * (grain - 0.5F) - 0.09F * cracks;
            auto const i = index(x, y);
            heights[i] = 0.012F * clods + 0.005F * aggregate + 0.002F * grit + 0.0012F * grain -
                         0.0015F * cracks;
            auto const k = i * 4;
            pixels[0][k] = byte(value);
            pixels[0][k + 1] = byte(value * (0.93F + 0.09F * wash));
            pixels[0][k + 2] = byte(value * (0.82F + 0.19F * wash));
            pixels[0][k + 3] = 255;
            pixels[1][k] = byte(0.6F * wash + 0.25F * clods + 0.15F * aggregate);
            pixels[1][k + 1] = byte(0.71F + 0.26F * soil);
            pixels[1][k + 3] = byte(0.5F * aggregate + 0.3F * grit + 0.2F * grain);
        }
    }
    // Scatter rounded, irregular stone chips into the periodic height field.
    // Wrap splats at the edges so their silhouettes and normals join across tiles.
    std::minstd_rand random{741};
    auto unit = [&] { return static_cast<float>(random()) / static_cast<float>(random.max()); };
    for (int n = 0; n < 1900; ++n) {
        int const cx = static_cast<int>(unit() * size), cy = static_cast<int>(unit() * size);
        float const deposit = pixels[1][index(cx, cy) * 4] / 255.F;
        if (unit() > 0.09F + 0.87F * glm::smoothstep(0.38F, 0.66F, deposit))
            continue;
        float const r = 1.1F + unit() * unit() * 5.5F;
        float const angle = unit() * std::numbers::pi_v<float>;
        glm::vec2 const axis{std::cos(angle), std::sin(angle)};
        float const aspect = 1.1F + unit() * 1.2F;
        float const tone = 0.32F + unit() * 0.66F;
        int const extent = static_cast<int>(std::ceil(r + 1));
        for (int dy = -extent; dy <= extent; ++dy)
            for (int dx = -extent; dx <= extent; ++dx) {
                auto const i = index(cx + dx, cy + dy);
                auto const k = i * 4;
                glm::vec2 const p{dx, dy};
                float const u = glm::dot(p, axis);
                float const v = glm::dot(p, glm::vec2{-axis.y, axis.x}) * aspect;
                float const d =
                    std::sqrt(u * u + v * v) / r + 0.22F * (pixels[1][k + 3] / 255.F - 0.5F);
                if (d >= 1.2F)
                    continue;
                float const edge = 1.F - glm::smoothstep(0.68F, 1.F, d);
                heights[i] += 0.0016F * r * (1.F - glm::smoothstep(0.15F, 1.F, d));
                for (int j = 0; j < 3; ++j)
                    pixels[0][k + j] = byte(glm::mix(
                        pixels[0][k + j] / 255.F * glm::smoothstep(0.4F, 1.2F, d), tone, edge));
                pixels[1][k + 1] = byte(glm::mix(pixels[1][k + 1] / 255.F, 0.74F, edge));
            }
    }
    constexpr float span = 2.F * ground_texture_metres / size;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            auto const normal = glm::normalize(
                glm::vec3{heights[index(x - 1, y)] - heights[index(x + 1, y)],
                          heights[index(x, y - 1)] - heights[index(x, y + 1)], span});
            for (int j = 0; j < 3; ++j)
                pixels[2][index(x, y) * 4 + j] = byte(normal[j] * 0.5F + 0.5F);
            pixels[2][index(x, y) * 4 + 3] = 255;
        }
    for (std::size_t i = 0; i < pixels.size(); ++i)
        ground_textures_[i] = std::make_unique<GpuTexture>(
            device, vk::Extent2D{.width = size, .height = size}, pixels[i],
            i == 0 ? TextureColorSpace::Srgb : TextureColorSpace::Linear);
    ground_material_.parameters = {.metallic_factor = 0.0F, .roughness_factor = 1.0F};
    ground_material_.triplanar_scale = 1.F / ground_texture_metres;
    ground_material_.base_color.texture = ground_textures_[0].get();
    ground_material_.metallic_roughness.texture = ground_textures_[1].get();
    ground_material_.normal.texture = ground_textures_[2].get();

    // 16 x 16 tiles per chunk avoids thousands of tiny draws. Ground and
    // buildings use separate meshes so surface detail stays off the buildings.
    float const chunk_size = continent.tile_size() * 16.0F;
    auto const bounds = continent.bounds();

    struct PendingDraw {
        scene::ModelDefinition::Source model;
        glm::vec3 origin;
        int grass_level;
        MaterialInfo const *material;
        std::array<glm::vec3, 2> bounds;
    };

    std::vector<PendingDraw> pending;
    auto append_geometry = [&](Geometry &geometry, MaterialInfo const &material,
                               int grass_level = 0) {
        if (geometry.vertices.empty())
            return;
        auto lower = geometry.vertices.front().position;
        auto upper = lower;
        for (auto const &vertex : geometry.vertices) {
            lower = glm::min(lower, vertex.position);
            upper = glm::max(upper, vertex.position);
        }
        scene::ModelDefinition::Source model{std::move(geometry.vertices),
                                             std::move(geometry.indices)};
        // World-space triplanar materials do not consume UV tangents.
        if (&material != &ground_material_ && material.normal.texture)
            model.generate_tangents();
        pending.push_back({.model = std::move(model),
                           .origin = geometry.origin,
                           .grass_level = grass_level,
                           .material = &material,
                           .bounds = {lower, upper}});
    };
    // Offline captures group grass across the whole map. Streaming groups it per page.
    std::array<Geometry, 8> grass;
    for (auto &batch : grass)
        batch.origin = glm::vec3{0};
    for (float z = bounds.min.y; z < bounds.max.y; z += chunk_size) {
        for (float x = bounds.min.x; x < bounds.max.x; x += chunk_size) {
            GroundBounds const chunk{{x, z}, glm::min(glm::vec2{x, z} + chunk_size, bounds.max)};
            std::map<std::uint32_t, Geometry> groups;
            groups[0].origin = {x, 0, z};
            for (auto const &block : continent.blocks()) {
                glm::vec3 const min{std::max(block.min.x, chunk.min.x), block.min.y,
                                    std::max(block.min.z, chunk.min.y)};
                glm::vec3 const max{std::min(block.max.x, chunk.max.x), block.max.y,
                                    std::min(block.max.z, chunk.max.y)};
                if (min.x >= max.x || min.z >= max.z)
                    continue;
                auto &buildings = groups[block.building];
                buildings.origin = {x, 0, z};
                if (block.shape != BlockShape::Box) {
                    // Emit each shaped object once from its owning chunk, preserving the
                    // complete outline across chunk boundaries.
                    if (block.min.x < chunk.min.x || block.min.x >= chunk.max.x ||
                        block.min.z < chunk.min.y || block.min.z >= chunk.max.y)
                        continue;
                    if (block.shape >= BlockShape::CylinderX) {
                        int const axis = block.shape == BlockShape::CylinderX   ? 0
                                         : block.shape == BlockShape::CylinderY ? 1
                                                                                : 2;
                        int const u_axis = (axis + 1) % 3;
                        int const v_axis = (axis + 2) % 3;
                        auto const center = (block.min + block.max) * 0.5F;
                        auto const radius = (block.max - block.min) * 0.5F;
                        auto const color = color_of(block.surface);
                        constexpr int sides = 12;
                        auto point = [&](int side, float height, float breadth) {
                            float const angle =
                                static_cast<float>(side) * 2 * std::numbers::pi_v<float> / sides;
                            auto position = center;
                            position[axis] += height * radius[axis];
                            position[u_axis] += std::cos(angle) * radius[u_axis] * breadth;
                            position[v_axis] += std::sin(angle) * radius[v_axis] * breadth;
                            return position;
                        };
                        for (int side = 0; side < sides; ++side) {
                            // Four rings give barrels a bowed stave profile; thin axial
                            // bounds produce wheels, and long bounds produce stacked logs.
                            constexpr std::array heights{-1.0F, -0.7F, 0.7F, 1.0F};
                            constexpr std::array breadths{0.87F, 1.0F, 1.0F, 0.87F};
                            for (std::size_t ring = 1; ring < heights.size(); ++ring) {
                                auto const a = point(side, heights[ring - 1], breadths[ring - 1]);
                                auto const b =
                                    point(side + 1, heights[ring - 1], breadths[ring - 1]);
                                auto const c = point(side + 1, heights[ring], breadths[ring]);
                                auto const d = point(side, heights[ring], breadths[ring]);
                                auto const shade = color * (side % 2 == 0 ? 1.0F : 0.78F);
                                buildings.triangle(a, b, c, shade);
                                buildings.triangle(a, c, d, shade);
                            }
                            auto bottom = center;
                            bottom[axis] = block.min[axis];
                            auto top = center;
                            top[axis] = block.max[axis];
                            buildings.triangle(bottom, point(side + 1, -1, 0.87F),
                                               point(side, -1, 0.87F), color);
                            buildings.triangle(top, point(side, 1, 0.87F),
                                               point(side + 1, 1, 0.87F), color);
                        }
                        continue;
                    }
                    auto const size = block.max - block.min;
                    bool const ridge_x = block.shape == BlockShape::GableX;
                    auto const base =
                        ridge_x ? block.min : glm::vec3{block.min.x, block.min.y, block.max.z};
                    auto const across = ridge_x ? glm::vec3{0, 0, size.z} : glm::vec3{size.x, 0, 0};
                    auto const along = ridge_x ? glm::vec3{size.x, 0, 0} : glm::vec3{0, 0, -size.z};
                    auto const peak = across * 0.5F + glm::vec3{0, size.y, 0};
                    auto color = color_of(block.surface);
                    if (block.surface == ContinentSurface::Roof) {
                        float const tint =
                            ground_noise(glm::vec2{block.min.x, block.min.z} / 13.F, 4096);
                        color = tint < 0.38F ? glm::vec3{0.085F, 0.135F, 0.16F}
                                             : color * (0.58F + 0.65F * tint);
                        auto const trim = color_of(ContinentSurface::Wood);
                        // The exposed truss follows the pitch on both ends of the roof.
                        if (size.y > 2.F) {
                            auto const depth = glm::normalize(along) * 0.06F;
                            for (auto const end : {base - depth, base + along + depth}) {
                                for (float fraction : {0.25F, 0.5F, 0.75F}) {
                                    auto const foot = end + across * fraction;
                                    float const h = size.y * (1.F - std::abs(2.F * fraction - 1.F));
                                    buildings.box(foot - glm::vec3{0.11F, 0, 0.11F},
                                                  foot + glm::vec3{0.11F, h, 0.11F}, trim);
                                }
                            }
                        }
                        auto const ridge = base + peak;
                        buildings.box(
                            glm::min(ridge, ridge + along) - glm::vec3{0.14F, 0.1F, 0.14F},
                            glm::max(ridge, ridge + along) + glm::vec3{0.14F, 0.13F, 0.14F}, trim);
                        for (auto const edge : {base, base + across})
                            buildings.box(
                                glm::min(edge, edge + along) - glm::vec3{0.08F, 0.16F, 0.08F},
                                glm::max(edge, edge + along) + glm::vec3{0.08F, 0.04F, 0.08F},
                                trim);
                    }
                    buildings.quad(base, peak, along, color);
                    buildings.quad(base + peak, across - peak, along, color);
                    auto const gable = block.surface == ContinentSurface::Roof
                                           ? color_of(ContinentSurface::Plaster)
                                           : color;
                    buildings.triangle(base + along, base + along + peak, base + along + across,
                                       gable);
                    buildings.triangle(base + across, base + peak, base, gable);
                    buildings.quad(base + along, across, -along, color);
                }
                else if (min.x < max.x && min.z < max.z)
                    buildings.box(min, max, color_of(block.surface));
            }
            wild_landscape(groups[0], continent, chunk);
            mill_fields(groups[0], continent, chunk);
            roadside_details(groups[0], continent, chunk);
            if (!stream_)
                ground_grass(grass, continent, chunk, false);
            // Keep sparse plains coarse; isolate expensive paved and mountainous areas.
            bool const paved = std::ranges::any_of(continent.patches(), [&](auto const &patch) {
                return glm::all(glm::greaterThan(patch.bounds.max, chunk.min)) &&
                       glm::all(glm::lessThan(patch.bounds.min, chunk.max));
            });
            bool const relief = touches_relief(continent, chunk);
            float const page = paved ? 32.F : relief ? 64.F : chunk_size;
            // A river uses the full volumetric mesh. Isolate its banks so
            // editing a nearby road does not also remesh the whole channel.
            auto add_page = [&](this auto const &self, glm::vec2 origin, float side) -> void {
                GroundBounds const bounds{origin, glm::min(origin + side, chunk.max)};
                if (side > 8 && continent.touches_river(bounds)) {
                    for (int i = 0; i < 4; ++i) {
                        auto const child = origin + glm::vec2(i & 1, i >> 1) * (side * 0.5F);
                        if (glm::all(glm::lessThan(child, bounds.max)))
                            self(child, side * 0.5F);
                    }
                    return;
                }
                Geometry terrain{.origin = {origin.x, 0, origin.y}, .vertices = {}, .indices = {}};
                ground(terrain, continent, bounds, GroundPaint{continent, bounds}, {},
                       stream_ != nullptr);
                ground_batches_.push_back({bounds.min, bounds.max, pending.size()});
                append_geometry(terrain, ground_material_);
            };
            for (float gz = z; gz < chunk.max.y; gz += page)
                for (float gx = x; gx < chunk.max.x; gx += page)
                    add_page({gx, gz}, page);
            for (auto &[id, geometry] : groups) {
                if (id && !geometry.vertices.empty())
                    buildings_.emplace_back(pending.size(), id);
                append_geometry(geometry, material_);
            }
        }
    }
    for (int group = 0; group < 8; ++group)
        append_geometry(grass[group], material_, group + 1);
    if (auto const mill = continent.anchors().find("MillWheel");
        mill != continent.anchors().end()) {
        auto const hub = mill->second;
        Geometry wheel{.origin = hub, .vertices = {}, .indices = {}};
        // A timber beam in the rotating YZ plane, extruded across the wheel.
        auto beam = [&](glm::vec3 a, glm::vec3 b, float width, float thickness, glm::vec3 color) {
            auto const u = b - a, v = glm::vec3{width, 0, 0},
                       w = glm::normalize(glm::cross(u, v)) * thickness;
            auto const corner = hub + a - (v + w) * .5F;
            wheel.quad(corner, v, u, color);
            wheel.quad(corner + w, u, v, color);
            wheel.quad(corner, u, w, color);
            wheel.quad(corner + v, w, u, color);
            wheel.quad(corner, w, v, color);
            wheel.quad(corner + u, v, w, color);
        };
        constexpr int buckets = 24;
        auto radial = [](int k) {
            float const angle = k * 2.F * std::numbers::pi_v<float> / buckets;
            return glm::vec3{0, std::cos(angle), std::sin(angle)};
        };
        auto const oak = glm::vec3{.265F, .118F, .044F};
        for (int k = 0; k < buckets; ++k) {
            auto const a = radial(k), b = radial(k + 1);
            for (float x : {-.42F, .42F}) {
                auto const center = glm::vec3{x, 0, 0};
                beam(center + a * 2.26F, center + b * 2.26F, .14F, .21F, oak);
                beam(center + a * 1.94F, center + b * 1.94F, .105F, .105F, oak * .6F);
                if (k % 2 == 0)
                    beam(center, center + a * 2.18F, .13F, .13F, oak * .85F);
            }
            beam(a * 2.08F, a * 2.57F, .98F, .09F, oak * (k % 2 == 0 ? 1.1F : .85F));
        }
        wheel.ellipsoid(hub, {.64F, .39F, .39F}, oak * .58F);
        for (auto const &part : continent.blocks())
            if (part.building && glm::all(glm::lessThanEqual(part.min, hub)) &&
                glm::all(glm::greaterThanEqual(part.max, hub))) {
                buildings_.emplace_back(pending.size(), part.building);
                break;
            }
        if (stream_)
            stream_->wheel = pending.size();
        append_geometry(wheel, material_);
    }
    if (stream_) {
        stream_->first_wing = pending.size();
        Geometry wing{.origin = {}, .vertices = {}, .indices = {}};
        glm::vec3 const feathers{0.052F, 0.065F, 0.085F};
        wing.triangle({0, 0, 0.38F}, {0, 0, -0.45F}, {0.42F, 0.07F, 0.04F}, feathers, true);
        wing.triangle({0.42F, 0.07F, 0.04F}, {0, 0, -0.45F}, {0.98F, -0.12F, -0.26F}, feathers,
                      true);
        append_geometry(wing, material_);
        // Local +Z is forward. Head and legs pivot at the neck and hips.
        for (auto species : {Stream::Sheep, Stream::Deer, Stream::Goat}) {
            bool const deer = species == Stream::Deer;
            bool const sheep = species == Stream::Sheep;
            glm::vec3 const coat = sheep  ? glm::vec3{0.91F, 0.83F, 0.68F}
                                   : deer ? glm::vec3{0.46F, 0.19F, 0.055F}
                                          : glm::vec3{0.33F, 0.27F, 0.23F};
            glm::vec3 const dark{0.064F, 0.042F, 0.031F};
            auto const face = sheep ? dark : coat;
            Geometry body{.origin = {}, .vertices = {}, .indices = {}};
            float const width = sheep ? 0.32F : 0.22F;
            body.ellipsoid({0, 0.08F, 0}, {width, sheep ? 0.34F : 0.265F, 0.63F}, coat);
            for (float z : {-0.35F, 0.34F})
                body.ellipsoid({0, 0.035F, z}, {width * 0.97F, 0.27F, 0.285F}, coat);
            body.ellipsoid({0, 0.09F, -0.61F}, {0.073F, 0.12F, 0.085F}, {0.9F, 0.79F, 0.6F});
            append_geometry(body, material_);
            Geometry head{.origin = {}, .vertices = {}, .indices = {}};
            float const neck = deer ? 0.48F : 0.22F;
            head.ellipsoid({0, neck * 0.43F, 0.04F}, {0.145F, neck * 0.59F + 0.085F, 0.16F}, coat);
            head.ellipsoid({0, neck, 0.17F}, {0.14F, 0.157F, 0.205F}, face);
            head.ellipsoid({0, neck - 0.058F, 0.32F}, {0.105F, 0.093F, 0.143F}, face * 0.82F);
            head.ellipsoid({0, neck - 0.053F, 0.44F}, {0.07F, 0.05F, 0.04F}, dark);
            for (float side : {-1.F, 1.F}) {
                float const x = side * 0.14F;
                head.box({x - 0.018F, neck + 0.012F, 0.2F}, {x + 0.018F, neck + 0.058F, 0.24F},
                         {0.01F, 0.01F, 0.01F});
                head.triangle({x, neck + 0.02F, 0.08F}, {2.1F * x, neck + 0.22F, 0.02F},
                              {x, neck + 0.13F, 0.18F}, coat, true);
                if (!sheep) {
                    glm::vec3 const horn{0.77F, 0.58F, 0.34F};
                    head.triangle({x, neck + 0.1F, 0.09F}, {1.75F * x, neck + 0.46F, -0.14F},
                                  {x * 0.44F, neck + 0.11F, 0.19F}, horn, true);
                    if (deer)
                        head.triangle({x * 1.24F, neck + 0.25F, 0.03F},
                                      {x * 2.4F, neck + 0.39F, 0.18F},
                                      {x * 1.08F, neck + 0.19F, 0.065F}, horn, true);
                }
            }
            append_geometry(head, material_);
            Geometry leg{.origin = {}, .vertices = {}, .indices = {}};
            auto const length = Stream::leg_length[species];
            leg.ellipsoid({0, -0.12F, 0}, {0.087F, 0.24F, 0.095F}, coat);
            leg.box({-0.037F, -length, -0.036F}, {0.037F, -0.1F, 0.036F}, face);
            leg.box({-0.061F, -length, -0.058F}, {0.061F, 0.078F - length, 0.085F}, dark);
            append_geometry(leg, material_);
        }
    }
    // Independent corners allow a dry cell to collapse without moving a wet neighbour.
    Geometry grid{.origin = {}, .vertices = {}, .indices = {}};
    for (int z = 0; z < WaterGrid::side; ++z)
        for (int x = 0; x < WaterGrid::side; ++x) {
            auto const base = static_cast<std::uint32_t>(grid.vertices.size());
            for (int k = 0; k < 4; ++k)
                grid.vertices.push_back({.position = {float(x), Terrain::spacing, float(z)},
                                         .uv = {float(k & 1), float(k >> 1)}});
            for (auto k : {0, 2, 3, 0, 3, 1})
                grid.indices.push_back(base + k);
        }
    water_material_ = material_;
    water_material_.parameters.roughness_factor = 0.22F;
    models_.reserve(pending.size());
    std::vector<GpuBuffer> staging;
    staging.reserve(pending.size() * 2);
    one_time_submit(device, [&](vk::raii::CommandBuffer const &commands) {
        MeshUploadBatch batch{commands, staging};
        water_model_ = std::make_unique<scene::GpuModel>(
            GpuMesh{device, grid.vertices, std::span<std::uint32_t const>{grid.indices}, &batch});
        for (auto const &entry : pending)
            models_.push_back(std::make_unique<scene::GpuModel>(
                GpuMesh{device, entry.model.vertices(0), entry.model.indices(0), &batch}));
    });
    draws_.reserve(pending.size());
    for (std::size_t index = 0; index < pending.size(); ++index) {
        auto const &entry = pending[index];
        if (entry.grass_level != 0)
            grass_batches_.push_back({.draw_index = draws_.size(), .level = entry.grass_level});
        draws_.push_back({.asset = models_[index].get(), .material = entry.material});
        auto &state = draws_.back().state;
        state.world_transform = glm::translate(glm::mat4{1.0F}, entry.origin);
        state.visible = entry.grass_level <= 4;
        state.local_bounds = entry.bounds;
    }
    if (stream_) {
        auto const first = stream_->first_wing;
        for (auto &part : std::span{draws_}.subspan(first))
            part.state.visible = false;
        // The batch contains one wing followed by one body, head and leg per species.
        auto const wing = draws_[first];
        std::vector<scene::Model> const parts(draws_.begin() + first + 1, draws_.end());
        draws_.erase(draws_.begin() + first, draws_.end());
        draws_.insert(draws_.end(), 2 * Stream::flock_count * Stream::birds_per_flock, wing);
        for (std::size_t species = 0; species < stream_->herds.size(); ++species) {
            stream_->herds[species] = draws_.size();
            for (int animal = 0; animal < 4 * Stream::herd_size; ++animal) {
                draws_.push_back(parts[species * 3]);
                draws_.push_back(parts[species * 3 + 1]);
                draws_.insert(draws_.end(), 4, parts[species * 3 + 2]);
            }
        }
    }
}

} // namespace lc1

namespace lc1 {

void ContinentView::animate_wildlife(std::span<scene::Model *> placements, glm::vec3 observer,
                                     float delta_seconds, double hour)
{
    auto &state = *stream_;
    if (state.wheel && water_) {
        auto &wheel = placements[*state.wheel]->state;
        auto const hub = glm::vec3(wheel.world_transform[3]);
        float const immersion = water_->depth_at(hub - glm::vec3{0, 2.57F, 0});
        if (wheel.visible && immersion > 0) {
            state.wheel_angle -= delta_seconds * std::min(.52F, immersion);
            wheel.world_transform = glm::rotate(glm::translate(glm::mat4(1), hub),
                                                state.wheel_angle, glm::vec3{1, 0, 0});
        }
    }
    state.flight_time += delta_seconds;
    // Each flight follows a fixed orbit. Exchange distant orbits at zero scale.
    constexpr float span = 176.F;
    auto const eye = glm::vec2{observer.x, observer.z};
    auto const cell = glm::floor(eye / span);
    auto index = state.first_wing;
    for (int i = 0; i < Stream::flock_count; ++i) {
        glm::vec2 const site = cell + glm::vec2{i % 2, i / 2};
        auto const center = site * span;
        float const phase = ground_noise(site, 4096) * 6.28F;
        float const t = state.flight_time * 0.24F + phase;
        glm::vec2 const radial{std::cos(t), std::sin(t)};
        glm::vec2 const tangent{-radial.y, radial.x};
        float const fade = 1.F - glm::smoothstep(110.F, span, glm::distance(center, eye));
        for (int j = 0; j < Stream::birds_per_flock; ++j) {
            float const rank = (j + 1) / 2;
            auto const p = center + radial * (32.F + (j % 2 ? 1.F : -1.F) * rank * 3.F) -
                           tangent * rank * 3.5F;
            float const altitude =
                std::max(26.F, Terrain::relief(*continent_, p) + 14.F) + 2.F * std::sin(t * 2 + j);
            auto const body =
                glm::rotate(glm::translate(glm::mat4{1}, glm::vec3{p.x, altitude, p.y}), -t,
                            glm::vec3{0, 1, 0});
            float const flap = 0.12F + 0.53F * std::sin(state.flight_time * 12.F + j * 2.F) *
                                           glm::smoothstep(-0.5F, 0.6F, std::sin(3 * t + j));
            for (float side : {-1.F, 1.F}) {
                auto &wing = placements[index++]->state;
                wing.visible = fade > 0;
                if (!wing.visible)
                    continue;
                auto const oriented = glm::rotate(body, side * flap + 0.19F, glm::vec3{0, 0, 1});
                wing.world_transform = glm::scale(oriented, glm::vec3{side, 1, 1} * fade);
            }
        }
    }
    for (auto *part : placements.subspan(state.herds.front()))
        part->state.visible = false;
    // Four neighbouring grazing grounds, with a continuous fade at the cell boundary.
    // Their positions and phases depend on geography, never on the frame rate.
    constexpr float range = 84.F;
    glm::vec2 const origin{-17, 47};
    auto const nearest = glm::floor((eye - origin) / range);
    float const daylight =
        glm::smoothstep(5.F, 7.F, float(hour)) * (1.F - glm::smoothstep(18.F, 20.F, float(hour)));
    for (int i = 0; i < 4; ++i) {
        auto const site = nearest + glm::vec2{i % 2, i / 2};
        auto const center = site * range + origin;
        auto const *region = continent_->region_at(center);
        if (!region || region->type == RegionType::Sea)
            continue;
        auto const type = region->type;
        auto const species =
            type == RegionType::Plain ? Stream::Sheep
            : type == RegionType::Forest || type == RegionType::Taiga || type == RegionType::Tundra
                ? Stream::Deer
                : Stream::Goat;
        float const fade = 1.F - glm::smoothstep(56.F, range, glm::distance(center, eye));
        if (fade <= 0)
            continue;
        for (int j = 0; j < Stream::herd_size; ++j) {
            float const seed = ground_noise(site + glm::vec2{float(j * 17), 41}, 4096);
            float const phase = seed * 6.28F;
            float const t = state.flight_time * (0.14F + seed * 0.05F) + phase;
            // Slow along the arc to graze, then bed down around the same pasture at night.
            float const angle = t - 0.94F * std::sin(t);
            glm::vec2 const radial{std::cos(angle), std::sin(angle)};
            glm::vec2 const tangent{-radial.y, radial.x};
            auto const anchor = center + glm::vec2{(j % 2) * 6 - 3, (j / 2) * 6 - 3};
            auto const wander = anchor + radial * ((2.8F + seed * 2.F) * daylight);
            auto const away = wander - eye;
            float const distance = glm::length(away);
            float const alert = 1.F - glm::smoothstep(1.5F, 9.F, distance);
            auto const escape = away / std::max(distance, 0.001F);
            auto const p = wander + escape * (5.F * alert);
            auto const ground = continent_->exterior(p);
            auto const *pasture = continent_->region_at(p);
            if (!ground || ground->height < -0.05F || ground->normal.y < 0.75F || !pasture ||
                !pasture->walkable() || continent_->location_at(p) || continent_->road_at(p))
                continue;
            float const pace = std::max(alert, 0.5F - 0.5F * std::cos(angle));
            float const stride = std::sin(state.flight_time * 8.F + phase) * pace * 0.5F;
            float const scale =
                fade * (j == 3 ? 0.71F : 1.F) * (species == Stream::Deer ? 1.14F : 0.92F);
            auto const heading =
                glm::mix(glm::mix(glm::vec2{std::cos(phase), std::sin(phase)}, tangent, daylight),
                         escape, alert);
            float const sleep = (1.F - daylight) * (1.F - alert);
            float const hip = Stream::leg_length[species] * (1.F - 0.64F * sleep);
            auto pose =
                glm::translate(glm::mat4{1}, glm::vec3{p.x, ground->height + scale * hip, p.y});
            pose =
                glm::scale(glm::rotate(pose, std::atan2(heading.x, heading.y), glm::vec3{0, 1, 0}),
                           glm::vec3{scale});
            auto part = state.herds[species] + (i * Stream::herd_size + j) * 6;
            auto draw = [&](glm::mat4 const &transform) {
                auto &model = placements[part++]->state;
                model.visible = true;
                model.world_transform = transform;
            };
            draw(pose);
            float const grazing =
                daylight * (1.F - alert) * (1.F - pace) * (1.08F + 0.2F * std::sin(4 * t));
            draw(glm::rotate(glm::translate(pose, glm::vec3{0, 0.13F, 0.44F}),
                             grazing + 0.32F * sleep, glm::vec3{1, 0, 0}));
            for (float x : {-1.F, 1.F})
                for (float z : {-1.F, 1.F})
                    draw(glm::rotate(glm::translate(pose, glm::vec3{0.15F * x, 0, 0.35F * z}),
                                     glm::mix(stride * x * z, 1.2F * z, sleep),
                                     glm::vec3{1, 0, 0}));
        }
    }
}

void ContinentView::set_grass_density(int density)
{
    auto &state = *stream_;
    state.density = density;
    for (auto &[_, groups] : state.resident)
        for (auto &group : groups)
            group.placement->state.visible = group.level <= density;
}

std::size_t ContinentView::grass_capacity_slack() const
{
    // Reserve room for nearby grass so streaming does not resize the frame slots on every page.
    std::size_t used = 0;
    for (auto const &[_, groups] : stream_->resident)
        used += groups.size();
    constexpr std::size_t budget = 8 * 100;
    return used < budget ? budget - used : 0;
}

void ContinentView::stream(scene::Scene &scene, Terrain const &terrain,
                           std::span<scene::Model *> placements, glm::vec3 observer)
{
    auto &state = *stream_;
    glm::vec2 const eye{observer.x, observer.z};
    bool const first = !displayed_;
    if (first || terrain != displayed_)
        sync_terrain(scene, terrain, placements);
    if (state.submitted) {
        if (state.submitted->fence.getStatus() == vk::Result::eNotReady)
            return;
        state.submitted.reset();
    }
    if (state.settled && glm::distance(*state.settled, eye) < 8.F)
        return;
    constexpr float load_radius = 112, release_radius = 160;
    auto distance = [&](GroundBatch const &batch) {
        return glm::distance(eye, glm::clamp(eye, batch.min, batch.max));
    };
    std::unique_ptr<PageUpload> ready;
    if (state.job.valid()) {
        if (state.job.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
            return;
        ready = state.job.get();
        if (state.source != terrain)
            ready.reset();
    }
    if (!ready) {
        struct Request {
            float distance;
            std::size_t index;
            bool detail;
            GroundBounds bounds;
        };

        std::vector<Request> requests;
        for (std::size_t i = 0; i < ground_batches_.size(); ++i) {
            auto const &batch = ground_batches_[i];
            bool const loaded = state.resident.contains(batch.draw);
            auto const d = distance(batch);
            if (loaded ? d > release_radius : d <= (first ? 32.F : load_radius))
                requests.push_back({d, i, !loaded, {batch.min, batch.max}});
        }
        if (requests.empty()) {
            if (!first)
                state.settled = eye;
            return;
        }
        std::ranges::sort(requests, {}, &Request::distance);
        if (!first && requests.size() > 4)
            requests.resize(4);
        auto prepare = [device = device_, continent = continent_, terrain, area = state.area,
                        requests = std::move(requests)] {
            auto upload = std::make_unique<PageUpload>(*device);
            auto const &commands = upload->commands.front();
            commands.begin({.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
            MeshUploadBatch batch{commands, upload->staging};
            auto mesh = [&](Geometry const &g) {
                return std::make_unique<scene::GpuModel>(GpuMesh{
                    *device, g.vertices, std::span<std::uint32_t const>{g.indices}, &batch});
            };
            for (auto const &r : requests) {
                Geometry surface{
                    .origin = {r.bounds.min.x, 0, r.bounds.min.y}, .vertices = {}, .indices = {}};
                if (r.detail)
                    surface = detailed_ground(*continent, terrain, r.bounds, *area);
                else
                    ground(surface, *continent, r.bounds, GroundPaint{*continent, r.bounds}, {},
                           true);
                auto &page = upload->pages.emplace_back(
                    StreamPage{r.index, r.detail, surface.origin, mesh(surface)});
                if (r.detail) {
                    std::array<Geometry, 8> grass{};
                    for (auto &group : grass)
                        group.origin = glm::vec3{0};
                    ground_grass(grass, *continent, r.bounds, true);
                    for (std::size_t i = 0; i < grass.size(); ++i)
                        if (!grass[i].vertices.empty())
                            page.grass[i] = mesh(grass[i]);
                }
            }
            commands.end();
            return upload;
        };
        if (!first) {
            state.source = terrain;
            state.job = std::async(std::launch::async, std::move(prepare));
            return;
        }
        ready = prepare();
    }

    // Existing copy barriers cover subsequent draws on this same graphics queue.
    // The fence also covers every earlier frame that borrowed the old meshes.
    vk::CommandBufferSubmitInfo command{.commandBuffer = *ready->commands.front()};
    device_->raii_queue().submit2(vk::SubmitInfo2{}.setCommandBufferInfos(command), *ready->fence);
    state.submitted = std::move(ready);
    for (auto &page : state.submitted->pages) {
        auto const &batch = ground_batches_[page.index];
        auto const d = distance(batch);
        if (page.detail ? d > release_radius : d < load_radius)
            continue;
        auto const index = batch.draw;
        auto &gpu = page.ground;
        scene::Model draw{.asset = gpu.get(), .material = &ground_material_};
        draw.state.world_transform = glm::translate(glm::mat4{1}, page.origin);
        draw.state.local_bounds = gpu->meshes().front().bounds();
        auto *placement = scene.add_model(draw);
        scene.remove_model(placements[index]);
        placements[index] = placement;
        draws_[index] = std::move(draw);
        models_[index].swap(gpu);
        if (!page.detail) {
            for (auto &group : state.resident.at(index)) {
                scene.remove_model(group.placement);
                page.grass[group.level - 1] = std::move(group.asset);
            }
            state.resident.erase(index);
            continue;
        }
        auto &groups = state.resident[index];
        for (int i = 0; i < 8; ++i) {
            auto &asset = page.grass[i];
            if (!asset)
                continue;
            scene::Model grass{.asset = asset.get(), .material = &material_};
            grass.state.local_bounds = asset->meshes().front().bounds();
            grass.state.visible = i < state.density;
            groups.push_back({std::move(asset), scene.add_model(std::move(grass)), i + 1});
        }
    }
    spdlog::debug("[terrain] streamed pages={} resident={} initial={}",
                  state.submitted->pages.size(), state.resident.size(), first);
}

void ContinentView::sync_buildings(scene::Scene &scene, Terrain const &terrain,
                                   std::span<scene::Model *> placements)
{
    for (auto [index, id] : buildings_)
        placements[index]->state.visible = draws_[index].state.visible = !terrain.collapsed(id);
    Geometry debris{.origin = {}, .vertices = {}, .indices = {}};
    for (auto id : terrain.ruins()) {
        auto const &f = continent_->foundations()[id - 1];
        for (float x = f.bounds.min.x + 0.5F; x < f.bounds.max.x; x += 1.25F)
            for (float z = f.bounds.min.y + 0.5F; z < f.bounds.max.y; z += 1.25F) {
                float const noise = ground_noise({x, z}, 4096);
                glm::ivec3 p = glm::ivec3(glm::round(glm::vec3{x, f.bottom, z} / Terrain::spacing));
                while (terrain.sample(*continent_, p).density >= 0)
                    --p.y;
                while (terrain.sample(*continent_, p + glm::ivec3(0, 1, 0)).density < 0)
                    ++p.y;
                auto const base = glm::vec3(p) * Terrain::spacing;
                debris.box(base - glm::vec3{0.24F, 0, 0.2F},
                           base + glm::vec3{noise * 0.65F, 0.35F + noise * 0.24F, 0.25F},
                           glm::vec3{0.42F, 0.37F, 0.31F} * (0.6F + noise));
            }
    }
    if (debris.vertices.empty()) {
        if (rubble_draw_)
            rubble_draw_->state.visible = false;
        return;
    }
    auto asset = std::make_unique<scene::GpuModel>(
        GpuMesh{*device_, debris.vertices, std::span<std::uint32_t const>{debris.indices}});
    if (rubble_draw_)
        scene.remove_model(rubble_draw_);
    rubble_ = std::move(asset);
    rubble_draw_ = scene.add_model({.asset = rubble_.get(), .material = &material_});
}

void ContinentView::sync_water(scene::Scene &scene,
                               std::shared_ptr<WaterSurface const> const &water,
                               float delta_seconds)
{
    water_time_ += delta_seconds;
    water_blend_ = std::min(1.F, water_blend_ + delta_seconds / float(WaterSurface::step_seconds));
    if (water != water_) {
        constexpr int side = WaterGrid::side;
        constexpr int pitch = WaterGrid::pitch;
        constexpr int stride = WaterGrid::stride;
        constexpr float g = Terrain::spacing;

        struct Page {
            std::shared_ptr<WaterGrid> grid = std::make_shared<WaterGrid>();
            int layers = 0;
            float low = std::numeric_limits<float>::max();
            float high = std::numeric_limits<float>::lowest();
        };

        std::map<std::pair<int, int>, Page> pages;
        if (water) {
            // Scatter the one-cell halo too, including diagonals. A neighbour may
            // have more flooded caves than this page, so levels are matched by height.
            for (std::size_t i = 0; i < water->columns.size(); ++i) {
                auto const &c = water->columns[i];
                if (c.depth < 0.005F)
                    continue;
                int const x0 = c.x - ((c.x % side + side) % side);
                int const z0 = c.z - ((c.z % side + side) % side);
                int const dx = c.x - x0, dz = c.z - z0;
                for (int z = z0 - (dz == 0 ? side : 0); z <= z0 + (dz == side - 1 ? side : 0);
                     z += side)
                    for (int x = x0 - (dx == 0 ? side : 0); x <= x0 + (dx == side - 1 ? side : 0);
                         x += side) {
                        auto &page = pages[{x, z}];
                        auto &samples = page.grid->samples;
                        int const cell = (c.z - z + 1) * pitch + c.x - x + 1;
                        int layer = 0;
                        while (cell + layer * stride < int(samples.size()) &&
                               samples[cell + layer * stride].z > 0)
                            ++layer;
                        if (cell + layer * stride >= int(samples.size()))
                            samples.resize((layer + 1) * stride, glm::vec4{0});
                        float const top = c.y * g + c.depth;
                        // Integral part identifies the bed for temporal interpolation.
                        // The half step tags outdoor columns across steep rapids.
                        float const bed = float(c.y) + (water->exposed[i] ? 0.5F : 0.F);
                        samples[cell + layer * stride] = {top, top, c.depth, bed};
                        if (x == x0 && z == z0)
                            page.layers = std::max(page.layers, layer + 1);
                        page.low = std::min(page.low, top);
                        page.high = std::max(page.high, top);
                    }
            }
        }
        decltype(water_grids_) next;
        std::size_t draw = 0;
        for (auto &[key, page] : pages) {
            if (!page.layers)
                continue;
            auto &grid = next[key];
            grid = page.grid;
            if (auto old = water_grids_.find(key); old != water_grids_.end()) {
                auto const &before = old->second->samples;
                auto &samples = page.grid->samples;
                for (std::size_t i = 0; i < samples.size(); ++i) {
                    auto &s = samples[i];
                    if (s.z == 0)
                        continue;
                    for (std::size_t j = i % stride; j < before.size(); j += stride) {
                        auto const &b = before[j];
                        if (b.z > 0 && b.w == s.w) {
                            s.x = std::lerp(b.x, b.y, water_blend_);
                            page.low = std::min(page.low, s.x);
                            page.high = std::max(page.high, s.x);
                            break;
                        }
                    }
                }
                if (samples == before)
                    grid = old->second;
            }
            for (int layer = 0; layer < page.layers; ++layer) {
                if (draw == water_draws_.size()) {
                    auto *model = scene.add_model(
                        {.asset = water_model_.get(), .material = &water_material_});
                    model->state.casts_shadow = false;
                    water_draws_.push_back(model);
                }
                auto *model = water_draws_[draw++];
                model->water.grid = grid;
                model->water.layer = layer;
                model->state.world_transform =
                    glm::translate(glm::mat4{1}, glm::vec3{key.first * g, 0, key.second * g});
                model->state.local_bounds = std::array{glm::vec3{-g, page.low, -g},
                                                       glm::vec3{side * g, page.high, side * g}};
            }
        }
        while (water_draws_.size() > draw) {
            scene.remove_model(water_draws_.back());
            water_draws_.pop_back();
        }
        water_grids_ = std::move(next);
        water_ = water;
        water_blend_ = 0;
    }
    for (auto *model : water_draws_) {
        model->water.blend = water_blend_;
        model->water.time = water_time_;
    }
}

void ContinentView::sync_terrain(scene::Scene &scene, Terrain const &terrain,
                                 std::span<scene::Model *> placements)
{
    if (terrain == displayed_)
        return;
    sync_buildings(scene, terrain, placements);
    auto changed = terrain.changed_bricks(displayed_.value_or(Terrain{}));
    auto area = stream_ ? std::make_shared<SurfaceArea>(stream_->natural)
                        : std::make_shared<SurfaceArea>(*continent_);
    for (auto const p : terrain.changed_bricks({})) {
        area->active.push_back(p);
        area->detailed.emplace(p.x / Terrain::brick_cells, p.z / Terrain::brick_cells);
    }
    if (stream_)
        stream_->area = area;
    if (!displayed_)
        changed = area->active;

    struct Replacement {
        std::size_t draw;
        Geometry geometry;
    };

    std::vector<Replacement> replacements;
    for (auto const &batch : ground_batches_) {
        GroundBounds const bounds{batch.min, batch.max};
        if (stream_ && !stream_->resident.contains(batch.draw))
            continue;
        if (!std::ranges::any_of(changed, [&](auto c) { return contains_brick(bounds, c); }))
            continue;
        auto geometry = detailed_ground(*continent_, terrain, bounds, *area);
        replacements.push_back({batch.draw, std::move(geometry)});
    }
    if (!replacements.empty()) {
        std::vector<std::unique_ptr<scene::GpuModel>> uploads;
        std::vector<GpuBuffer> staging;
        // Submit the whole edit together. Keep old scene assets alive until the
        // upload fence on the graphics queue has covered the preceding draws.
        one_time_submit(*device_, [&](vk::raii::CommandBuffer const &commands) {
            MeshUploadBatch upload{commands, staging};
            for (auto const &[index, g] : replacements)
                uploads.push_back(std::make_unique<scene::GpuModel>(GpuMesh{
                    *device_, g.vertices, std::span<std::uint32_t const>{g.indices}, &upload}));
        });
        for (std::size_t i = 0; i < uploads.size(); ++i) {
            auto const index = replacements[i].draw;
            auto &gpu = uploads[i];
            scene::Model draw{.asset = gpu.get(), .material = &ground_material_};
            draw.state.world_transform =
                glm::translate(glm::mat4(1), replacements[i].geometry.origin);
            draw.state.local_bounds = gpu->meshes().front().bounds();
            auto *placement = scene.add_model(draw);
            scene.remove_model(placements[index]);
            placements[index] = placement;
            draws_[index] = std::move(draw);
            models_[index] = std::move(gpu);
        }
    }
    displayed_ = terrain;
}

std::span<ContinentView::GrassBatch const> ContinentView::grass_batches() const
{
    return grass_batches_;
}

std::span<scene::Model const> ContinentView::draw_items() const
{
    return draws_;
}

} // namespace lc1
