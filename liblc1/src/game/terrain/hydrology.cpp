#include "lc1/game/terrain/hydrology.hpp"
#include "lc1/error.hpp"
#include "lc1/game/continent/continent.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>
#include <unordered_set>

namespace lc1 {
namespace {
constexpr float grid = Terrain::spacing;
constexpr float area = grid * grid;
constexpr int sky = std::numeric_limits<int>::max();
constexpr float basin_side = 64;
constexpr double step_seconds = WaterSurface::step_seconds;
constexpr glm::ivec3 sides[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};

bool raining(std::uint64_t step)
{
    return step % 480 >= 80 && step % 480 < 160;
}
} // namespace

float WaterSurface::depth_at(glm::vec3 p) const
{
    auto const x = std::round(p.x / grid), z = std::round(p.z / grid);
    auto it = std::ranges::lower_bound(columns, x, {}, &WaterColumn::x);
    for (; it != columns.end() && it->x == x; ++it)
        if (it->z == z && p.y >= it->y * grid - grid && p.y < it->y * grid + it->depth)
            return it->y * grid + it->depth - p.y;
    return 0;
}

// All air samples reachable vertically form one communicating column.
// Intervals at identical XZ can be separated by any number of solid layers.
Hydrology::Span Hydrology::interval(Continent const &land, Terrain const &terrain, glm::ivec3 p)
{
    if (auto it = spans_.find(p); it != spans_.end())
        return it->second;
    glm::vec2 const xz = glm::vec2(p.x, p.z) * grid;
    auto const bounds = land.bounds();
    auto solid = [&](int y) { return terrain.sample(land, {p.x, y, p.z}).density < 0; };
    if (glm::any(glm::lessThan(xz, bounds.min)) ||
        glm::any(glm::greaterThanEqual(xz, bounds.max)) || solid(p.y))
        return spans_[p] = {p.y, p.y};
    int top = int(std::ceil(Terrain::relief(land, xz) / grid));
    if (auto i = edited_top_.find({p.x, p.z}); i != edited_top_.end())
        top = std::max(top, i->second);
    int low = p.y, high = p.y + 1;
    while (!solid(low - 1))
        --low;
    while (high <= top && !solid(high))
        ++high;
    Span const span{low, high > top ? sky : high};
    for (int y = low; y < high; ++y)
        spans_[{p.x, y, p.z}] = span;
    return span;
}

void Hydrology::load(Continent const &land, Terrain const &terrain, WaterState const &saved)
{
    *this = Hydrology{};
    auto const bounds = land.bounds();
    auto const size = glm::ivec2(glm::ceil((bounds.max - bounds.min) / basin_side));
    width_ = size.x;
    for (int z = 0; z < size.y; ++z)
        for (int x = 0; x < size.x; ++x) {
            auto const p = bounds.min + (glm::vec2(x, z) + 0.5F) * basin_side;
            auto const region = land.region_at(glm::min(p, bounds.max - glm::vec2(0.01F)));
            bool const ocean = region && region->type == RegionType::Sea;
            basins_.push_back({ocean ? -1.F : Terrain::relief(land, p), ocean ? -2 : -1, {}});
        }
    for (int i = 0; i < int(basins_.size()); ++i) {
        auto &b = basins_[i];
        if (b.outlet == -2)
            continue;
        float lowest = b.elevation;
        for (auto d : sides) {
            int x = i % width_ + d.x, z = i / width_ + d.z;
            if (x < 0 || x >= width_ || z < 0 || z >= size.y)
                continue;
            int j = z * width_ + x;
            if (basins_[j].elevation < lowest) {
                b.outlet = j;
                lowest = basins_[j].elevation;
            }
        }
    }
    bool const fresh = saved.runoff.empty();
    if (fresh && (saved.step || saved.vapor || saved.remainder || !saved.columns.empty()))
        throw Error("missing water catchments");
    step_ = saved.step;
    raining_ = raining(step_);
    remainder_ = saved.remainder;
    vapor_ = fresh ? basins_.size() * basin_side * basin_side * 0.002 : saved.vapor;
    runoff_ = fresh ? std::vector<double>(basins_.size()) : saved.runoff;
    if (runoff_.size() != basins_.size() || !std::isfinite(vapor_) || vapor_ < 0 ||
        !(remainder_ >= 0 && remainder_ < step_seconds) ||
        std::ranges::any_of(runoff_, [](double v) { return !std::isfinite(v) || v < 0; }))
        throw Error("invalid water cycle state");
    for (auto const &r : land.rivers()) {
        if (r.spring_flow <= 0)
            continue;
        glm::ivec2 const p(glm::round(r.from / grid));
        glm::ivec2 const tile((r.from - bounds.min) / basin_side);
        int const basin = tile.y * width_ + tile.x;
        int const bed = int(std::ceil(Terrain::relief(land, glm::vec2(p) * grid) / grid));
        springs_.push_back({{p.x, bed, p.y}, basin, r.spring_flow, r.elevations.x});
        basins_[basin].spring_rate += r.spring_flow;
        // Start with one weather cycle of stored recharge. It is part of
        // the saved catchment budget, never regenerated when loading a save.
        if (fresh)
            runoff_[basin] += 120.0 * r.spring_flow;
    }
    if (fresh) {
        // Initial head falls downstream. Only initialization fills a river:
        // subsequent inflow comes from the catchment, even after a diversion.
        for (auto const &r : land.rivers()) {
            auto lo = glm::ivec2(glm::ceil((glm::min(r.from, r.to) - r.radius) / grid));
            auto hi = glm::ivec2(glm::floor((glm::max(r.from, r.to) + r.radius) / grid));
            for (int z = lo.y; z <= hi.y; ++z)
                for (int x = lo.x; x <= hi.x; ++x) {
                    glm::vec2 const pos = glm::vec2(x, z) * grid;
                    auto const axis = r.to - r.from;
                    float const t =
                        std::clamp(glm::dot(pos - r.from, axis) / glm::dot(axis, axis), 0.F, 1.F);
                    if (glm::distance(pos, r.from + t * axis) > r.radius)
                        continue;
                    int const y = int(std::ceil(Terrain::relief(land, pos) / grid));
                    // Fast reaches start with a shallow sheet. A summit pool or
                    // flat reach can retain water almost to the lip.
                    float const level = r.elevation(t) - (r.elevations.x > r.elevations.y
                                                              ? r.depth - 0.34F
                                                              : (0.18F + 0.12F * t) * r.depth);
                    float const depth = level - y * grid;
                    if (depth > 0) {
                        auto &column = water_[{x, y, z}];
                        column.depth = std::max(column.depth, depth);
                    }
                }
        }
    }
    else {
        for (auto const &c : saved.columns) {
            glm::vec2 const p = glm::vec2(c.x, c.z) * grid;
            if (!std::isfinite(c.depth) || c.depth <= 0 || glm::any(glm::lessThan(p, bounds.min)) ||
                glm::any(glm::greaterThanEqual(p, bounds.max)) ||
                c.y == std::numeric_limits<int>::min() || c.y == sky ||
                terrain.sample(land, {c.x, c.y, c.z}).density < 0 ||
                terrain.sample(land, {c.x, c.y - 1, c.z}).density >= 0 ||
                !water_.emplace(glm::ivec3(c.x, c.y, c.z), Column{c.depth}).second)
                throw Error("invalid water column");
        }
    }
    reshape(land, terrain);
    generated_ = fresh && terrain.empty();
}

void Hydrology::reshape(Continent const &land, Terrain const &terrain, Terrain const &previous)
{
    generated_ = false;
    std::unordered_set<glm::ivec2> changed;
    for (auto brick : terrain.changed_bricks(previous))
        for (int x = brick.x; x < brick.x + Terrain::brick_cells; ++x)
            for (int z = brick.z; z < brick.z + Terrain::brick_cells; ++z) {
                changed.emplace(x, z);
                auto &top = edited_top_[{x, z}];
                top = std::max(top, brick.y + Terrain::brick_cells);
            }
    auto affected = [&](glm::ivec3 p) { return changed.contains({p.x, p.z}); };
    std::erase_if(spans_, [&](auto const &entry) { return affected(entry.first); });
    // Editing a single bank must not scan the catchments of the whole continent.
    std::unordered_set<int> cleared;
    auto collect_rain = [&](glm::ivec2 p) {
        glm::vec2 const pos = glm::vec2(p) * grid;
        auto const b = land.bounds();
        if (glm::any(glm::lessThan(pos, b.min)) || glm::any(glm::greaterThanEqual(pos, b.max)))
            return;
        auto const index = glm::ivec2((pos - b.min) / basin_side);
        int const basin = index.y * width_ + index.x;
        auto &cells = basins_[basin].rain_cells;
        if (cleared.insert(basin).second)
            std::erase_if(cells, affected);
        int const base = int(std::ceil(Terrain::relief(land, pos) / grid));
        int const start = std::max(base, edited_top_.contains(p) ? edited_top_.at(p) : base);
        int y = start;
        while (terrain.sample(land, {p.x, y - 1, p.y}).density >= 0)
            --y;
        if (y >= base)
            return;
        cells.push_back({p.x, y, p.y});
    };
    for (auto p : changed)
        collect_rain(p);
    std::erase_if(rapids_, [&](glm::vec3 p) {
        return changed.contains(glm::ivec2(glm::round(glm::vec2(p.x, p.z) / grid)));
    });
    std::erase_if(flowing_, [&](glm::vec3 p) {
        return changed.contains(glm::ivec2(glm::round(glm::vec2(p.x, p.z) / grid)));
    });

    std::vector<std::pair<glm::ivec3, Column>> displaced;
    for (auto it = water_.begin(); it != water_.end();) {
        if (surface_ && !affected(it->first)) {
            ++it;
            continue;
        }
        auto const &p = it->first;
        if (it->second.depth >= .005F)
            damp_[{p.x, p.y + int(std::round(it->second.depth / grid)), p.z}] = 1;
        displaced.push_back(*it);
        it = water_.erase(it);
    }
    if (surface_ && displaced.empty())
        return;
    for (auto [p, column] : displaced) {
        int const bottom = p.y;
        // Backfill displaces water upwards. An opened floor drains into the
        // newly connected lower space. Closed cavities retain their own head.
        while (terrain.sample(land, p).density < 0)
            ++p.y;
        auto const span = interval(land, terrain, p);
        p.y = span.bottom;
        auto &target = water_[p];
        target.depth += column.depth;
        if (p.y == bottom)
            target.transport = column.transport;
    }
    publish();
}

void Hydrology::weather()
{
    constexpr double tile_area = basin_side * basin_side;
    auto const count = basins_.size();
    double const rain = raining_ ? std::min(vapor_ / count, 0.00004 * tile_area) : 0;
    vapor_ = std::max(0., vapor_ - rain * count);
    std::vector<double> incoming(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto &volume = runoff_[i];
        auto const &b = basins_[i];
        // An excavation receives only this second's precipitation on its
        // open footprint. It never taps runoff stored by the surrounding tile.
        double const direct = rain * area / tile_area;
        if (direct > 0)
            for (auto p : b.rain_cells)
                water_[p].depth += float(direct / area);
        volume += rain - direct * b.rain_cells.size();
        if (b.outlet == -2) {
            // The ocean exchanges water with the same atmospheric reservoir.
            double const evaporated = std::min(volume, 0.000012 * tile_area);
            volume -= evaporated;
            vapor_ += evaporated;
            continue;
        }
        // Recharge below the spring head is sheltered from surface evaporation.
        double const excess = std::max(0., volume - 120.0 * b.spring_rate);
        double const evaporated = raining_ ? 0. : std::min(excess, 0.000006 * tile_area);
        volume -= evaporated;
        vapor_ += evaporated;
        if (b.outlet >= 0) {
            double const out = (excess - evaporated) * 0.5;
            incoming[b.outlet] += out;
            volume -= out;
        }
    }
    for (std::size_t i = 0; i < count; ++i)
        runoff_[i] += incoming[i];
}

void Hydrology::flow(Continent const &land, Terrain const &terrain)
{
    flowing_.clear();
    rapids_.clear();
    impacts_.clear();
    // A vacated waterline dries over 24 seconds of simulation time.
    std::erase_if(damp_, [](auto const &entry) { return entry.second <= step_seconds / 24; });
    for (auto &[key, wet] : damp_)
        wet -= float(step_seconds / 24);
    // Only a changing waterline leaves a new mark. Remember the height before
    // springs and transfers without inserting every wet column into damp_.
    for (auto &[p, column] : water_) {
        column.transport = {};
        column.previous_top =
            column.depth >= .005F ? p.y + int(std::round(column.depth / grid)) : sky;
    }
    for (auto const &[vent, basin, rate, source_head] : springs_) {
        auto const span = interval(land, terrain, vent);
        if (span.ceiling != sky)
            continue; // A buried vent cannot migrate onto the dam.
        auto const key = glm::ivec3(vent.x, span.bottom, vent.z);
        auto const found = water_.find(key);
        float const head = span.bottom * grid + (found == water_.end() ? 0.F : found->second.depth);
        double const volume = std::min({runoff_[basin], rate * step_seconds,
                                        double(std::max(0.F, source_head - head) * area)});
        if (volume <= 0)
            continue;
        runoff_[basin] -= volume;
        water_[key].depth += float(volume / area);
        flowing_.push_back({vent.x * grid, head, vent.z * grid});
    }

    // Reuse the published spatial order. References into water_ survive insertions
    // during this sweep, and dry cells are erased only after all transfers.
    struct Cell {
        glm::ivec3 p;
        int ceiling;
        Column *column; // Borrows the water_ entry through the end of the sweep.
        std::array<Cell const *, 4> adjacent{}; // Linked after cells stops growing.
    };

    std::vector<Cell> cells;
    cells.reserve(water_.size());
    if (water_.size() == surface_->columns.size()) {
        for (std::size_t i = 0; i < surface_->columns.size(); ++i) {
            auto const &c = surface_->columns[i];
            glm::ivec3 const p{c.x, c.y, c.z};
            auto it = water_.find(p);
            if (it == water_.end())
                break;
            cells.push_back({p, surface_->exposed[i] ? sky : spans_.at(p).ceiling, &it->second});
        }
    }
    if (cells.size() != water_.size()) {
        cells.clear();
        for (auto &[p, column] : water_)
            if (column.depth > 0)
                cells.push_back({p, interval(land, terrain, p).ceiling, &column});
        std::ranges::sort(cells, {}, [](Cell const &c) { return std::tuple{c.p.x, c.p.z, c.p.y}; });
    }
    // Merge the sorted sweep with its two positive offsets. Open columns
    // connected at their floors can exchange water without a vertical search.
    std::array<std::size_t, 2> cursor{};
    for (auto &c : cells) {
        if (c.ceiling != sky)
            continue;
        for (std::size_t axis = 0; axis < 2; ++axis) {
            auto const target = c.p + sides[2 * axis];
            auto &j = cursor[axis];
            while (j < cells.size() &&
                   (cells[j].ceiling != sky ||
                    std::tie(cells[j].p.x, cells[j].p.z) < std::tie(target.x, target.z)))
                ++j;
            if (j == cells.size() || cells[j].p.x != target.x || cells[j].p.z != target.z)
                continue;
            if (cells[j].p.y <= c.p.y)
                c.adjacent[2 * axis] = &cells[j];
            if (c.p.y <= cells[j].p.y)
                cells[j].adjacent[2 * axis + 1] = &c;
        }
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        auto const &here = cells[step_ % 2 ? cells.size() - 1 - i : i];
        auto const p = here.p;
        float &h = here.column->depth;
        if (!raining_ && here.ceiling == sky) {
            float const evap = std::min(h, 0.000045F);
            h -= evap;
            vapor_ += evap * area;
        }
        for (std::size_t side = 0; side < std::size(sides); ++side) {
            auto const d = sides[side];
            auto const *adjacent = here.adjacent[side];
            auto q = p + d;
            // Search only the wetted part of the shared vertical face.
            while (q.y < here.ceiling && (q.y - p.y) * grid < h) {
                auto const other = adjacent ? Span{adjacent->p.y, sky} : interval(land, terrain, q);
                if (other.bottom == other.ceiling) {
                    ++q.y;
                    continue;
                }
                float const available = h - (q.y - p.y) * grid;
                auto const target = glm::ivec3(q.x, other.bottom, q.z);
                Column *destination = adjacent ? adjacent->column : nullptr;
                if (!destination) {
                    auto const it = water_.find(target);
                    if (it != water_.end())
                        destination = &it->second;
                }
                float const level = destination ? destination->depth : 0;
                float const difference = (p.y - target.y) * grid + h - level;
                if (difference > 0.0001F) {
                    float const amount = std::min(available * 0.45F, difference * 0.2F);
                    // Only actual downhill transfers throw up spray. Subsample in
                    // world space so a stationary cascade has stable emitters.
                    if (difference > 0.12F && amount > 0.012F && (p.x + 3 * p.z) % 5 == 0)
                        rapids_.push_back(
                            {(p.x + 0.5F * d.x) * grid, p.y * grid + h, (p.z + 0.5F * d.z) * grid});
                    // Each face transports amount * grid² m³. Average the two
                    // face velocities on each axis at the column centre.
                    auto const flux =
                        glm::vec2(d.x, d.z) * (amount * grid / float(2 * step_seconds));
                    if (!destination)
                        destination = &water_[target];
                    here.column->transport += flux;
                    destination->transport += flux;
                    if (difference > .35F && amount > .015F && (p.x + 3 * p.z) % 5 == 0)
                        impacts_.push_back(
                            {target.x * grid, target.y * grid + level + amount, target.z * grid});
                    destination->depth += amount;
                    h -= amount;
                }
                q.y = other.ceiling;
            }
        }
    }
    std::erase_if(water_, [&](auto const &entry) {
        auto const &[p, column] = entry;
        auto const old = column.previous_top;
        if (old != sky &&
            (column.depth < .005F || p.y + int(std::round(column.depth / grid)) != old))
            damp_[{p.x, old, p.z}] = 1;
        return column.depth <= 0;
    });
}

void Hydrology::publish()
{
    auto result = std::make_shared<WaterSurface>();
    result->raining = raining_;
    result->springs = flowing_;
    result->rapids = rapids_;
    result->impacts = impacts_;
    // Sort a single set of keys and borrows, then publish all parallel arrays
    // in that order. No lookups by position are needed to recover velocities.
    std::vector<std::pair<glm::ivec3, Column const *>> ordered;
    ordered.reserve(water_.size());
    for (auto const &[p, column] : water_)
        if (column.depth > 0)
            ordered.emplace_back(p, &column);
    std::ranges::sort(ordered, {}, [](auto const &entry) {
        auto const &p = entry.first;
        return std::tie(p.x, p.z, p.y);
    });
    result->columns.reserve(ordered.size());
    result->exposed.reserve(ordered.size());
    result->velocity.reserve(ordered.size());
    for (auto const &[p, column] : ordered) {
        // A flooded interval can carry pressure above its roof. Only expose
        // the submerged part to the renderer; keep the full volume in the solver.
        int const ceiling = spans_.at(p).ceiling;
        float const depth =
            ceiling == sky ? column->depth : std::min(column->depth, float(ceiling - p.y) * grid);
        result->columns.push_back({p.x, p.y, p.z, depth});
        result->exposed.push_back(ceiling == sky);
        auto const v = column->transport / std::max(.01F, depth);
        result->velocity.push_back(v / std::max(1.F, glm::length(v) / 4.F));
        damp_.erase({p.x, p.y + int(std::round(depth / grid)), p.z});
    }
    for (auto const &[key, wet] : damp_)
        result->damp.emplace_back(glm::vec3(key) * grid, wet);
    if (!surface_ || surface_->velocity != result->velocity || surface_->damp != result->damp ||
        surface_->impacts != result->impacts || surface_->exposed != result->exposed ||
        surface_->rapids != result->rapids || surface_->raining != result->raining ||
        surface_->springs != result->springs || surface_->columns != result->columns)
        surface_ = std::move(result);
}

void Hydrology::update(Continent const &land, Terrain const &terrain, float seconds)
{
    remainder_ += seconds;
    if (remainder_ < step_seconds)
        return;
    while (remainder_ >= step_seconds) {
        remainder_ -= step_seconds;
        raining_ = raining(++step_);
        if (step_ % 4 == 0)
            weather();
        flow(land, terrain);
    }
    publish();
}

WaterState Hydrology::save() const
{
    WaterState state{step_, remainder_, vapor_, runoff_, surface_->columns};
    for (auto &column : state.columns)
        column.depth = water_.at({column.x, column.y, column.z}).depth;
    return state;
}
} // namespace lc1
