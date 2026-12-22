#include "layout.hpp"
#include "lc1/error.hpp"
#include "lc1/game/continent/continent.hpp"
#include <array>
#include <fstream>
#include <rfl/yaml.hpp>
#include <utility>

namespace lc1 {
namespace {
using XZ = std::array<float, 2>;
using XYZ = std::array<float, 3>;

struct PlaceFile {
    std::uint32_t id;
    std::string name;
    LocationType type;
    XZ low, high, entrance;
};

struct RoadFile {
    std::uint32_t id;
    std::string name;
    std::uint32_t from, to;
    float width;
    std::vector<XZ> points;
};

struct RidgeFile {
    XZ start, end;
    float radius, peak, crest;
    rfl::DefaultVal<float> ruggedness{0.F};
    rfl::DefaultVal<float> erosion_scale{0.F};
};

struct TunnelFile {
    XYZ from, to;
    float radius;
};

struct RiverFile {
    XZ from, to;
    float radius, depth;
    float spring_flow;
    rfl::DefaultVal<std::array<float, 2>> elevations{};
    rfl::DefaultVal<float> spring_radius{0.F};
};

struct RoutineFile {
    std::string name;
    XZ home, work, exchange, rest;
    float start;
    DailyTask task;
};

struct MapFile {
    std::string id;
    std::uint32_t version;
    XZ origin;
    float tile_size;
    XYZ spawn;
    std::vector<PlaceFile> locations;
    std::vector<RoutineFile> routines;
    std::vector<RoadFile> roads;
    std::vector<RidgeFile> ridges;
    std::vector<TunnelFile> tunnels;
    std::uint32_t seed;
    float minimum_support;
    std::vector<RiverFile> rivers;
    std::vector<XYZ> pilgrim_path;
};

struct CoastFile {
    std::array<unsigned, 2> size;
    std::vector<std::array<unsigned, 4>> runs;
};

template <class T> T read_map(char const *path)
{
    std::ifstream stream{path};
    if (!stream)
        throw Error("cannot open map {}", path);
    auto file = rfl::yaml::read<T, rfl::NoOptionals, rfl::NoExtraFields>(stream);
    if (!file)
        throw Error("cannot read map {}: {}", path, file.error().what());
    return std::move(*file);
}
} // namespace

Continent Continent::make_present(std::span<ContinentBlock const> spawn_blocks,
                                  std::uint32_t version)
{
    auto map = read_map<MapFile>(version == 1 ? "runtime/server/maps/present-v1.yaml"
                                              : "runtime/server/maps/present.yaml");
    if (map.id != "present" || map.version != version)
        throw Error("expected present map version {}", version);
    auto const coast = read_map<CoastFile>(version == 1 ? "runtime/server/maps/present-v1-land.yaml"
                                                        : "runtime/server/maps/present-land.yaml");
    constexpr RegionId plain{1}, sea{5};
    auto const [columns, rows] = coast.size;
    auto xz = [](XZ p) { return glm::vec2{p[0], p[1]}; };
    auto xyz = [](XYZ p) { return glm::vec3{p[0], p[1], p[2]}; };
    ContinentData data{
        .origin = xz(map.origin),
        .tile_size = map.tile_size,
        .tiles = std::vector(rows, std::vector(columns, TileData{sea})),
        .spawn = xyz(map.spawn),
        .patches = {},
        .blocks = {},
        .regions = {{plain, "Imperial Lowlands", RegionType::Plain},
                    {RegionId{2}, "Woodlands", RegionType::Forest},
                    {RegionId{3}, "Northern Range", RegionType::Highlands},
                    {RegionId{4}, "Western Wastes", RegionType::Wasteland},
                    {RegionId{6}, "Northern Tundra", RegionType::Tundra},
                    {RegionId{7}, "Boreal Forest", RegionType::Taiga},
                    {RegionId{8}, "Eastern Isles", RegionType::Archipelago},
                    {sea, "Open Sea", RegionType::Sea}},
        .locations = {},
        .roads = {},
    };
    for (auto const &[row, first, last, region] : coast.runs) {
        if (row >= rows || first >= last || last > columns)
            throw Error("invalid present land run {},{},{}", row, first, last);
        for (auto i = first; i < last; ++i)
            data.tiles[row][i].region = RegionId{region};
    }
    for (auto const &r : map.routines) {
        if (!data.routines
                 .emplace(r.name, DailyRoutine{xz(r.home), xz(r.work), xz(r.exchange), xz(r.rest),
                                               r.start, r.task})
                 .second)
            throw Error("duplicate daily routine {}", r.name);
    }
    for (auto &p : map.locations) {
        auto const tile = glm::floor((xz(p.entrance) - data.origin) / data.tile_size);
        if (!(tile.x >= 0 && tile.y >= 0 && tile.x < columns && tile.y < rows))
            throw Error("invalid entrance for {}", p.name);
        auto const region =
            data.tiles[static_cast<unsigned>(tile.y)][static_cast<unsigned>(tile.x)].region;
        data.locations.push_back({LocationId{p.id},
                                  std::move(p.name),
                                  p.type,
                                  region,
                                  {xz(p.low), xz(p.high)},
                                  xz(p.entrance)});
    }
    for (auto &r : map.roads) {
        Road road{RoadId{r.id},     std::move(r.name), LocationId{r.from},
                  LocationId{r.to}, r.width,           {}};
        for (auto point : r.points)
            road.points.push_back(xz(point));
        data.roads.push_back(std::move(road));
    }
    for (auto const &r : map.ridges)
        data.hills.push_back({xz(r.start), r.radius, r.peak, xz(r.end), r.crest,
                              r.ruggedness.value(), r.erosion_scale.value()});
    for (auto const &t : map.tunnels)
        data.tunnels.push_back({xyz(t.from), xyz(t.to), t.radius});
    for (auto p : map.pilgrim_path)
        data.pilgrim_path.push_back(xyz(p));
    data.seed = map.seed;
    data.minimum_support = map.minimum_support;
    for (auto const &r : map.rivers)
        data.rivers.push_back({xz(r.from), xz(r.to), r.radius, r.depth, r.spring_flow,
                               xz(r.elevations.value()), r.spring_radius.value()});
    add_starter_buildings(data);
    add_patrol_house(data);
    add_regional_settlements(data);
    add_mill_walk(data);
    data.identity = {map.id, map.version};
    return Continent{std::move(data), spawn_blocks};
}
} // namespace lc1
