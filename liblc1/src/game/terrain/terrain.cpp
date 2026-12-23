#include "lc1/game/terrain/terrain.hpp"
#include "density.hpp"
#include "lc1/error.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/terrain/ground-noise.hpp"
#include "lc1/game/world/tree.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <variant>

namespace lc1 {
namespace {
constexpr int side = Terrain::brick_cells;
constexpr int count = side * side * side;
constexpr int per_chunk = Terrain::chunk_cells / side;
using density::band;
using density::quantize;
using Material = TerrainMaterial;

struct DenseBrick {
    std::array<std::int16_t, count> density;
    std::array<Material, count> material;

    TerrainSample at(int i) const { return {density[i], material[i]}; }

    void set(int i, TerrainSample s)
    {
        density[i] = s.density;
        material[i] = s.material;
    }
};

using Brick = std::variant<std::monostate, TerrainSample, std::shared_ptr<DenseBrick const>>;
using Chunk = std::array<Brick, per_chunk * per_chunk * per_chunk>;

ChunkCoord divide(glm::ivec3 p, int n)
{
    auto floor_div = [n](int v) { return v / n - (v % n < 0); };
    return {floor_div(p.x), floor_div(p.y), floor_div(p.z)};
}

int slot(glm::ivec3 p, int n)
{
    auto local = [n](int v) { return (v % n + n) % n; };
    return local(p.x) + n * (local(p.y) + n * local(p.z));
}

glm::ivec3 unpack(int i, int n)
{
    return {i % n, i / n % n, i / (n * n)};
}

glm::ivec3 coords(ChunkCoord c)
{
    return {c.x, c.y, c.z};
}

float rounded_cut(float field, float cavity, float width)
{
    float const blend = std::max(0.F, width - std::abs(field - cavity));
    return std::max(field, cavity) + blend * blend / (4 * width);
}

TerrainSample base(Continent const &continent, glm::ivec3 point)
{
    auto const p = glm::vec3(point) * Terrain::spacing;
    float const field = Terrain::base_density(continent, p);
    auto const density = quantize(field);
    if (density >= 0)
        return {density, Material::Air};
    // World-space strata are independent of Chunk load order and the edited surface.
    float const soil_depth = 1.5F + 0.5F * std::sin(p.x * 0.13F + 0.7F) * std::cos(p.z * 0.17F);
    return {density, -field > soil_depth ? Material::Rock : Material::Soil};
}

float resistance(Material m, float y)
{
    switch (m) {
    case Material::Air:
        return 0;
    case Material::Sand:
        return 0.5F;
    case Material::Soil:
        return 1;
    case Material::Gravel:
        return 2;
    case Material::Rock:
        return 4.F + std::max(0.F, -y) * 0.05F;
    }
    std::unreachable();
}

void settle(std::span<glm::ivec3 const> modified, bool cut, float bottom, auto const &read,
            auto const &write)
{
    constexpr glm::ivec3 down{0, -1, 0};
    constexpr glm::ivec3 lateral[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    constexpr TerrainSample air{32767, Material::Air};
    auto compare = [](glm::ivec3 a, glm::ivec3 b) {
        return std::tie(a.y, a.x, a.z) < std::tie(b.y, b.x, b.z);
    };
    using Points = std::set<glm::ivec3, decltype(compare)>;
    Points loose, rock;
    auto enqueue = [&](glm::ivec3 p) {
        auto const m = read(p).material;
        if (m == Material::Rock)
            rock.insert(p);
        else if (m != Material::Air)
            loose.insert(p);
    };
    for (auto const p : modified) {
        if (!cut)
            enqueue(p);
        else {
            for (int i = 1; i < 8; ++i) {
                enqueue(p + unpack(i, 2));
                enqueue(p - unpack(i, 2));
            }
        }
    }
    while (!loose.empty()) {
        auto p = *loose.begin();
        loose.erase(loose.begin());
        auto const s = read(p);
        if (s.material == Material::Air || s.material == Material::Rock)
            continue;
        auto target = p;
        if (read(p + down).material == Material::Air) {
            // Soil can bridge a short gap to a supported neighbouring column.
            if (s.material == Material::Soil && std::ranges::any_of(lateral, [&](glm::ivec3 d) {
                    return read(p + d).density < 0 && read(p + d + down).density < 0;
                }))
                continue;
            target += down;
        }
        else if (s.material == Material::Gravel || s.material == Material::Sand) {
            for (auto d : lateral) {
                if (read(p + d).density < 0 || read(p + d + down).density < 0)
                    continue;
                if (s.material == Material::Gravel && read(p + d + 2 * down).density < 0)
                    continue;
                target = p + d + down;
                break;
            }
        }
        if (target == p)
            continue;
        while (read(target + down).density >= 0)
            target += down;
        write(p, air);
        write(target, s);
        enqueue(p - down);
        for (auto d : lateral)
            enqueue(p + d);
        enqueue(target);
    }

    // A vertical ray below every modification and authored void continues
    // through solid rock. This bound is a proof of support, not an edit limit.

    Points stable;
    for (auto root : rock) {
        if (stable.contains(root) || read(root).material != Material::Rock)
            continue;
        Points component;
        std::vector<glm::ivec3> stack{root};
        bool supported = false;
        while (!stack.empty()) {
            auto p = stack.back();
            stack.pop_back();
            if (p.y * Terrain::spacing < bottom || stable.contains(p)) {
                supported = true;
                break;
            }
            if (!component.insert(p).second)
                continue;
            // Edges of the same Freudenthal subdivision used by surface extraction.
            for (int i = 1; i < 8; ++i) {
                auto const d = unpack(i, 2);
                for (auto q : {p + d, p - d}) {
                    if (q == p + down)
                        continue;
                    if (!component.contains(q) && read(q).density < 0)
                        stack.push_back(q);
                }
            }
            if (read(p + down).density < 0)
                stack.push_back(p + down);
        }
        if (supported) {
            stable.merge(component);
            continue;
        }
        // Detached components translate together to their first contact.
        std::vector<std::pair<glm::ivec3, TerrainSample>> falling;
        for (auto p : component) {
            falling.emplace_back(p, read(p));
            write(p, air);
        }
        int drop = 1;
        while (std::ranges::all_of(falling, [&](auto const &entry) {
            return read(entry.first + drop * down).density >= 0;
        }))
            ++drop;
        for (auto const &[p, s] : falling)
            write(p + (drop - 1) * down, s);
    }
}
} // namespace

float Terrain::relief(Continent const &continent, glm::vec2 point)
{
    auto const &chunk = continent.chunk_at(point);
    float height = chunk.elevated ? continent.geography(point).x : 0.F;
    for (auto index : chunk.hills) {
        auto const &hill = continent.hills()[index];
        if (height >= hill.peak)
            continue;
        auto const &end = hill.end ? *hill.end : hill.center;
        if (point.x < std::min(hill.center.x, end.x) - hill.radius ||
            point.x > std::max(hill.center.x, end.x) + hill.radius ||
            point.y < std::min(hill.center.y, end.y) - hill.radius ||
            point.y > std::max(hill.center.y, end.y) + hill.radius)
            continue;
        auto offset = point - hill.center;
        if (hill.end) {
            auto const axis = end - hill.center;
            float const length_squared = glm::dot(axis, axis);
            if (length_squared > 0)
                offset -= axis * std::clamp(glm::dot(offset, axis) / length_squared, 0.F, 1.F);
        }
        float const squared = glm::dot(offset, offset);
        if (squared >= hill.radius * hill.radius)
            continue;
        if (hill.end) {
            float const distance = std::sqrt(squared);
            float profile = 1.F - glm::smoothstep(hill.crest, hill.radius, distance);
            if (hill.erosion_scale > 0 && hill.ruggedness > 0) {
                // Displace the spine and branch its gullies on the scale of
                // the range. Taper to zero inside the authored footprint.
                auto const p =
                    point / hill.erosion_scale + glm::vec2{float(continent.seed() % 997), 0};
                auto noise = [](glm::vec2 v) { return 2.F * ground_noise(v, 4096) - 1.F; };
                auto const warp = glm::vec2{noise(p), noise(p + glm::vec2{37, 83})};
                auto q = p + .37F * warp;
                float folds = 0;
                for (float amplitude : {.26F, .13F, .065F, .0325F}) {
                    float const ridge = 1.F - std::abs(noise(q));
                    folds += amplitude * ridge * ridge;
                    q = glm::vec2(1.76F * q.x + 1.32F * q.y, 1.76F * q.y - 1.32F * q.x) +
                        glm::vec2{43, 71};
                }
                float const axis = glm::length(offset / hill.radius + .34F * warp);
                float const taper = 1.F - glm::smoothstep(.14F, 1.F, distance / hill.radius);
                float const spine = std::max(0.F, 1.F - axis);
                profile = taper * glm::mix(profile, spine * (.5F + folds), hill.ruggedness);
            }
            else if (hill.ruggedness > 0) {
                // Carve oblique gullies inside the existing footprint, with sharper summits.
                auto const q = point + glm::vec2{float(continent.seed() % 997), 0};
                float const folds = std::abs(std::sin(q.x * 0.023F + q.y * 0.039F +
                                                      1.4F * std::sin(q.y * 0.043F))) *
                                        0.21F +
                                    std::abs(std::sin(q.y * 0.104F - q.x * 0.069F)) * 0.075F;
                float const spine = 1.F - distance / hill.radius;
                profile = glm::mix(profile, spine * (1.F - folds), hill.ruggedness);
            }
            height = std::max(height, hill.peak * profile);
            continue;
        }
        float const falloff = 1 - std::sqrt(squared) / hill.radius;
        height = std::max(height, hill.peak * falloff * falloff);
    }
    // Exposed rock breaks into ribs and staggered ledges around the high
    // cirque. The trail and channel profiles below cut through these folds.
    if (height > 32 && !continent.pilgrim_path().empty()) {
        auto const source = continent.pilgrim_path().back();
        auto const p = point - glm::vec2{source.x, source.z};
        float const mask = glm::smoothstep(32.F, 105.F, height) *
                           (1 - glm::smoothstep(118.F, 171.F, glm::length(p)));
        if (mask > 0) {
            float const angle = 0.16F * p.y + 0.06F * p.x + 1.35F * std::sin(.085F * p.x);
            float const ribs =
                std::abs(std::sin(angle)) + .4F * std::abs(std::sin(2.7F * angle + .32F * p.x));
            height += mask * (6.F * (.93F - ribs) + 1.7F * std::sin(height * .42F + .11F * p.y) +
                              .72F * std::sin(p.x * .8F + p.y * .43F));
        }
    }
    for (auto index : chunk.rivers) {
        auto const &r = continent.rivers()[index];
        float const extent = r.valley_radius();
        if (point.x < std::min(r.from.x, r.to.x) - extent ||
            point.x > std::max(r.from.x, r.to.x) + extent ||
            point.y < std::min(r.from.y, r.to.y) - extent ||
            point.y > std::max(r.from.y, r.to.y) + extent)
            continue;
        auto const axis = r.to - r.from;
        auto const offset = point - r.from;
        float const u = std::clamp(glm::dot(axis, offset) / glm::dot(axis, axis), 0.F, 1.F);
        float const distance = glm::length(offset - axis * u);
        float const bank = distance / r.radius;
        if (distance < extent && extent > r.radius) {
            // A flared valley instead of a narrow slot through high shoulders.
            // Beyond a bend, spare the elevated bed of the previous reach.
            float const overhang = std::max(0.F, -glm::dot(offset, axis) / glm::length(axis));
            float const flank = std::max(0.F, distance - r.radius);
            float const bench =
                r.elevation(u) + 3.3F * overhang + .27F * flank + .043F * flank * flank;
            height = glm::mix(std::min(height, bench), height,
                              glm::smoothstep(r.radius, extent, distance));
        }
        if (bank < 1) {
            float const variation =
                0.06F * std::sin(point.x * 1.7F + point.y * 0.8F + float(continent.seed() % 1024));
            // Cut from the surrounding slopes to the authored long profile.
            // Let the banks meet the original surface even on steep traverses.
            float const bed = r.elevation(u) - r.depth - variation;
            height = glm::mix(std::min(height, bed), height, glm::smoothstep(0.16F, 1.F, bank));
        }
    }
    // The shrine sits on a level apron cut into the cirque. Feather its
    // perimeter below the masonry, with the last switchback meeting the sill.
    if (!continent.pilgrim_path().empty()) {
        auto const end = continent.pilgrim_path().back();
        float const apron = glm::length(glm::max(
            glm::abs(point - glm::vec2(end.x, end.z)) - glm::vec2(6.5F, 5.5F), glm::vec2(0)));
        if (apron < 4)
            height = glm::mix(end.y, height, glm::smoothstep(0.F, 4.F, apron));
    }
    auto const trail = continent.trail_sample(point);
    if (trail.w < 8.F)
        height = glm::mix(trail.y, height, glm::smoothstep(2.F, 8.F, trail.w));
    return height;
}

float Terrain::base_density(Continent const &continent, glm::vec3 point)
{
    float field = point.y - relief(continent, {point.x, point.z});
    for (auto const &t : continent.tunnels()) {
        auto const axis = t.to - t.from;
        float const squared = glm::dot(axis, axis);
        float const u =
            squared > 0 ? std::clamp(glm::dot(point - t.from, axis) / squared, 0.F, 1.F) : 0.F;
        // Round the intersection of the tunnel and hillside over three samples.
        // This keeps a thin, jagged wedge from forming at the mouth. Both
        // collision and rendering consume the same zero crossing.
        float const void_field = t.radius - glm::distance(point, t.from + axis * u);
        float const width = std::min(tunnel_blend, t.radius);
        field = rounded_cut(field, void_field, width);
    }
    return field;
}

struct Terrain::Data {
    std::map<ChunkCoord, std::shared_ptr<Chunk const>> chunks;
};

std::vector<glm::ivec3> Terrain::changed_bricks(Terrain const &previous) const
{
    std::set<std::array<int, 3>> result;
    auto collect = [&](Terrain const &a, Terrain const &b) {
        if (!a.data_)
            return;
        for (auto const &[coord, chunk] : a.data_->chunks) {
            Chunk const *prior = nullptr;
            if (b.data_) {
                auto it = b.data_->chunks.find(coord);
                if (it != b.data_->chunks.end())
                    prior = it->second.get();
            }
            if (chunk.get() == prior)
                continue;
            for (int i = 0; i < static_cast<int>(chunk->size()); ++i) {
                if (std::holds_alternative<std::monostate>((*chunk)[i]) ||
                    (prior && (*prior)[i] == (*chunk)[i]))
                    continue;
                auto const brick = coords(coord) * per_chunk + unpack(i, per_chunk);
                for (int corner = 0; corner < 8; ++corner) {
                    auto const p = (brick - unpack(corner, 2)) * side;
                    result.insert({p.x, p.y, p.z});
                }
            }
        }
    };
    collect(*this, previous);
    collect(previous, *this);
    std::vector<glm::ivec3> points;
    points.reserve(result.size());
    for (auto p : result)
        points.emplace_back(p[0], p[1], p[2]);
    return points;
}

float Terrain::lowest_edit() const
{
    float low = 0;
    if (data_)
        for (auto const &[coord, chunk] : data_->chunks)
            low = std::min(low, static_cast<float>(coord.y) * chunk_cells * spacing - spacing);
    return low;
}

bool Terrain::overlaps(glm::vec3 low, glm::vec3 high) const
{
    if (!data_)
        return false;
    auto const first = divide(glm::ivec3(glm::floor(low / spacing)) - 1, chunk_cells);
    auto const last = divide(glm::ivec3(glm::ceil(high / spacing)) + 1, chunk_cells);
    for (int x = first.x; x <= last.x; ++x)
        for (int y = first.y; y <= last.y; ++y)
            for (int z = first.z; z <= last.z; ++z)
                if (data_->chunks.contains({x, y, z}))
                    return true;
    return false;
}

TerrainSample Terrain::sample(Continent const &continent, glm::ivec3 point) const
{
    if (data_) {
        auto const it = data_->chunks.find(divide(point, chunk_cells));
        if (it != data_->chunks.end()) {
            auto const &brick = (*it->second)[slot(coords(divide(point, side)), per_chunk)];
            if (auto const *s = std::get_if<TerrainSample>(&brick))
                return *s;
            if (auto const *d = std::get_if<std::shared_ptr<DenseBrick const>>(&brick))
                return (*d)->at(slot(point, side));
        }
    }
    return base(continent, point);
}

Terrain::Terrain(std::span<TerrainRecord const> records)
{
    if (records.empty())
        return;
    auto data = std::make_shared<Data>();
    std::map<ChunkCoord, std::shared_ptr<Chunk>> chunks;
    for (auto const &r : records) {
        glm::ivec3 const key{r.x, r.y, r.z};
        auto &chunk = chunks[divide(key, per_chunk)];
        if (!chunk)
            chunk = std::make_shared<Chunk>();
        auto &brick = (*chunk)[slot(key, per_chunk)];
        auto const n = r.density.size();
        if (!std::holds_alternative<std::monostate>(brick) || (n != 1 && n != count) ||
            r.material.size() != n ||
            glm::any(glm::lessThan(key, glm::ivec3(std::numeric_limits<int>::min() / side))) ||
            glm::any(glm::greaterThan(key, glm::ivec3(std::numeric_limits<int>::max() / side))))
            throw Error("invalid terrain brick at {},{},{}", r.x, r.y, r.z);
        auto dense = std::make_shared<DenseBrick>();
        for (std::size_t i = 0; i < n; ++i) {
            int d = r.density[i], m = r.material[i];
            if (d < -32767 || d > 32767 || m < 0 || m > static_cast<int>(Material::Gravel) ||
                (m == 0) != (d >= 0))
                throw Error("invalid terrain sample at brick {},{},{}", r.x, r.y, r.z);
            dense->set(static_cast<int>(i),
                       {static_cast<std::int16_t>(d), static_cast<Material>(m)});
        }
        if (n == 1)
            brick = dense->at(0);
        else
            brick = std::move(dense);
    }
    for (auto &[k, c] : chunks)
        data->chunks.emplace(k, std::move(c));
    data_ = std::move(data);
}

std::vector<TerrainRecord> Terrain::records() const
{
    std::vector<TerrainRecord> result;
    if (!data_)
        return result;
    for (auto const &[key, chunk] : data_->chunks) {
        for (int i = 0; i < static_cast<int>(chunk->size()); ++i) {
            auto const &brick = (*chunk)[i];
            if (std::holds_alternative<std::monostate>(brick))
                continue;
            auto const p = coords(key) * per_chunk + unpack(i, per_chunk);
            auto &record = result.emplace_back(TerrainRecord{p.x, p.y, p.z, {}, {}});
            auto append = [&](TerrainSample s) {
                record.density.push_back(s.density);
                record.material.push_back(static_cast<int>(s.material));
            };
            if (auto const *s = std::get_if<TerrainSample>(&brick))
                append(*s);
            else {
                auto const &dense = *std::get<std::shared_ptr<DenseBrick const>>(brick);
                for (int j = 0; j < count; ++j)
                    append(dense.at(j));
            }
        }
    }
    return result;
}

void Terrain::sync_tree_roots(std::span<Tree const> trees)
{
    TreeRoots roots;
    for (auto const &tree : trees)
        if (tree.definition.landscape.value()) {
            auto p = tree.position();
            roots.emplace(p.x, p.z);
        }
    roots_ = roots.empty() ? nullptr : std::make_shared<TreeRoots const>(std::move(roots));
}

Terrain::TreeRoots const &Terrain::tree_roots() const
{
    static TreeRoots const empty;
    return roots_ ? *roots_ : empty;
}

bool Terrain::collapsed(std::uint32_t building) const
{
    return building && ruins_ && std::ranges::binary_search(*ruins_, building);
}

std::vector<std::uint32_t> const &Terrain::ruins() const
{
    static std::vector<std::uint32_t> const empty;
    return ruins_ ? *ruins_ : empty;
}

void Terrain::restore_ruins(Continent const &continent, std::vector<std::uint32_t> ids)
{
    std::ranges::sort(ids);
    if (!ids.empty() && (!ids.front() || ids.back() > continent.foundations().size() ||
                         std::ranges::adjacent_find(ids) != ids.end()))
        throw Error("invalid collapsed building id");
    ruins_ =
        ids.empty() ? nullptr : std::make_shared<std::vector<std::uint32_t> const>(std::move(ids));
}

std::vector<ChunkCoord> Terrain::edit(Continent const &continent, TerrainEdit const &brush)
{
    auto const axis = brush.to - brush.from;
    float const length = glm::length(axis);
    auto const direction = length > 0 ? axis / length : glm::normalize(brush.direction);
    bool const cut = brush.fill == Material::Air;
    float const extent = brush.radius + band;
    // Keep a one-cell core for narrow tools and cap the transition at the stored SDF band.
    float const width = std::min(brush.radius - spacing, band);
    auto const lo = glm::ceil((glm::min(brush.from, brush.to) - extent) / spacing);
    auto const hi = glm::floor((glm::max(brush.from, brush.to) + extent) / spacing);
    if (!(brush.radius > 0 && brush.blend >= 0 && brush.blend <= band && brush.power >= 0 &&
          std::isfinite(brush.power) && std::isfinite(length) &&
          std::isfinite(glm::length(direction)) && brush.fill <= Material::Gravel &&
          glm::all(glm::greaterThan(lo, glm::vec3(std::numeric_limits<int>::min()))) &&
          glm::all(
              glm::lessThan(hi, glm::vec3(static_cast<float>(std::numeric_limits<int>::max()))))))
        throw Error("invalid terrain brush");
    std::map<ChunkCoord, std::shared_ptr<DenseBrick>> writes;
    std::set<ChunkCoord> dirty;
    // Parallel paths start at the front of the tool sweep. Read only pre-edit samples.
    auto blocked = [&](glm::vec3 p, float along) {
        for (float t = 0; t <= along + extent; t += spacing * 0.5F) {
            auto const q = glm::ivec3(glm::round((p - direction * t) / spacing));
            if (resistance(sample(continent, q).material, q.y * spacing) > brush.power)
                return true;
        }
        return false;
    };
    bool affected_solid = false;
    std::vector<glm::ivec3> modified;
    auto write = [&](glm::ivec3 point, TerrainSample value) {
        auto const key = divide(point, side);
        auto &brick = writes[key];
        if (!brick) {
            brick = std::make_shared<DenseBrick>();
            for (int i = 0; i < count; ++i)
                brick->set(i, sample(continent, coords(key) * side + unpack(i, side)));
        }
        brick->set(slot(point, side), value);
        for (int i = 0; i < 8; ++i)
            dirty.insert(divide(point - unpack(i, 2), chunk_cells));
    };
    glm::ivec3 const first(lo), last(hi);
    for (int z = first.z; z <= last.z; ++z)
        for (int y = first.y; y <= last.y; ++y)
            for (int x = first.x; x <= last.x; ++x) {
                glm::ivec3 const point{x, y, z};
                auto const p = glm::vec3(point) * spacing;
                float const along = glm::dot(p - brush.from, direction);
                float const distance =
                    glm::length((p - brush.from) - direction * std::clamp(along, 0.F, length)) -
                    brush.radius;
                auto const bounds = continent.bounds();
                if (distance >= band || p.x < bounds.min.x || p.z < bounds.min.y ||
                    p.x > bounds.max.x || p.z > bounds.max.y)
                    continue;
                auto const old = sample(continent, point);
                // A fill owns its closed boundary. Otherwise the zero samples of an
                // exactly reversed cut form an internal sheet of air.
                auto const tool = quantize(distance);
                auto density = cut ? std::max(old.density, quantize(-distance))
                                   : std::min(old.density, tool == 0 ? std::int16_t{-1} : tool);
                // Round the lip against the unedited exterior. Using the original
                // field makes repeated cuts idempotent. Never change which samples
                // the tool can remove, or leave a groove after reversing the cut.
                if (brush.blend > 0) {
                    // Blend against earlier strokes too. Preserve the clamped SDF outside the tool.
                    float const field = old.density * (band / 32767.F);
                    density = quantize(cut ? rounded_cut(field, -distance, brush.blend)
                                           : -rounded_cut(-field, -distance, brush.blend));
                }
                else if (width > 0 && std::abs(distance) < width && density >= 0) {
                    float const field = base_density(continent, p);
                    if (field >= 0 && field < width) {
                        auto const rounded = quantize(rounded_cut(field, -distance, width));
                        if (cut)
                            density = std::max(density, rounded);
                        else if (old.density == rounded)
                            density = std::min(density, quantize(field));
                    }
                }
                if (density == old.density || (cut && blocked(p, along)))
                    continue;
                auto const material = density >= 0      ? Material::Air
                                      : old.density < 0 ? old.material
                                                        : brush.fill;
                affected_solid |= old.density < 0;
                if ((old.density < 0) != (density < 0))
                    modified.push_back(point);
                write(point, {density, material});
            }
    if (writes.empty() || (cut && !affected_solid) ||
        (brush.require_material_change && modified.empty()))
        return {};
    // Only the edited neighbourhood can have lost support. Keep the same working
    // Bricks until all displacement is resolved, then publish one snapshot.
    auto read = [&](glm::ivec3 p) {
        auto found = writes.find(divide(p, side));
        return found == writes.end() ? sample(continent, p) : found->second->at(slot(p, side));
    };
    float bottom = std::min(lowest_edit(), lo.y * spacing);
    for (auto const &t : continent.tunnels())
        bottom = std::min(bottom, std::min(t.from.y, t.to.y) - t.radius);
    settle(modified, cut, bottom, read, write);
    auto next = data_ ? std::make_shared<Data>(*data_) : std::make_shared<Data>();
    std::map<ChunkCoord, std::shared_ptr<Chunk>> changed;
    for (auto &[key, dense] : writes) {
        auto const coord = divide(coords(key), per_chunk);
        auto &chunk = changed[coord];
        if (!chunk) {
            auto &previous = next->chunks[coord];
            chunk = previous ? std::make_shared<Chunk>(*previous) : std::make_shared<Chunk>();
            previous = chunk;
        }
        auto &brick = (*chunk)[slot(coords(key), per_chunk)];
        auto const first_sample = dense->at(0);
        if (std::ranges::all_of(dense->density,
                                [&](auto d) { return d == first_sample.density; }) &&
            std::ranges::all_of(dense->material,
                                [&](auto m) { return m == first_sample.material; }))
            brick = first_sample;
        else
            brick = std::move(dense);
    }
    data_ = std::move(next);
    // One support sample per square metre immediately beneath the footing.
    // Check the final settled field, including material that fell outside the brush.
    std::uint32_t id = 0;
    for (auto const &foundation : continent.foundations()) {
        ++id;
        auto const [a, b] = foundation.bounds;
        int const y = static_cast<int>(std::floor(foundation.bottom / spacing)) - 1;
        if (collapsed(id) || !std::ranges::any_of(dirty, [&](ChunkCoord c) {
                auto const min = glm::vec2(c.x, c.z) * (chunk_cells * spacing);
                return c.y == divide({0, y, 0}, chunk_cells).y && glm::all(glm::lessThan(min, b)) &&
                       glm::all(glm::greaterThan(min + chunk_cells * spacing, a));
            }))
            continue;
        int total = 0, supported = 0;
        for (float x = a.x + 0.5F; x < b.x; ++x)
            for (float z = a.y + 0.5F; z < b.y; ++z) {
                ++total;
                supported += sample(continent,
                                    {int(std::round(x / spacing)), y, int(std::round(z / spacing))})
                                 .density < 0;
            }
        if (supported < total * continent.minimum_support()) {
            auto ids = ruins();
            ids.push_back(id);
            restore_ruins(continent, std::move(ids));
        }
    }
    return {dirty.begin(), dirty.end()};
}
} // namespace lc1
