#include "lc1/game/terrain/terrain.hpp"
#include "lc1/game/physics/character-motion.hpp"
#include "lc1/game/physics/world-collision.hpp"
#include "lc1/game/session/game-simulation.hpp"
#include "lc1/game/world/game-world.hpp"
#include "lc1/game/world/world-snapshot.hpp"
#include "support/check.hpp"
#include "support/save-slot.hpp"
#include <algorithm>
#include <fstream>
#include <glm/glm.hpp>
#include <rfl/yaml.hpp>
#include <set>

namespace tests {
using namespace lc1;

namespace {
Continent plain(float z = 0)
{
    return Continent{ContinentData{
        .origin = {-32, z - 32},
        .tile_size = 16,
        .tiles = std::vector(4, std::vector<TileData>(4)),
        .spawn = {0, 0, z},
        .patches = {},
        .blocks = {},
        .regions = {{RegionId{1}, "Plain", RegionType::Plain}},
        .locations = {},
        .roads = {},
    }};
}

TerrainEdit const tunnel{{-10, -4, 4}, {10, -4, 4}, 1.15F, 10};
} // namespace

void terrain_edits()
{
    auto const continent = plain();
    Terrain t;
    auto const before = t;
    auto dirty = t.edit(continent, tunnel);
    check(std::ranges::find(dirty, ChunkCoord{-1, -1, 0}) != dirty.end() &&
              std::ranges::find(dirty, ChunkCoord{0, -1, 0}) != dirty.end(),
          "both sides of seam invalidated");
    for (int i = -40; i <= 40; ++i) {
        check(t.sample(continent, {i, -16, 16}).density > 0, "continuous tunnel");
        check(before.sample(continent, {i, -16, 16}).density < 0, "previous snapshot unchanged");
    }
    check(t.edit(continent, tunnel).empty(), "repeat cut is idempotent");
    auto const roof = WorldCollision{continent, {}, {}, &t}.ceiling_above({0, -4, 4}, 8, 0.75F);
    check(roof && *roof > -4 && *roof < -2, "wide sweep finds the excavated roof across the seam");
    auto const cut = t;
    t.edit(continent, {{0, -5.25F, 4}, {0, -4, 4}, 0.6F, 0, TerrainMaterial::Soil});
    check(t.sample(continent, {0, -16, 16}).material == TerrainMaterial::Soil &&
              cut.sample(continent, {0, -16, 16}).material == TerrainMaterial::Air,
          "backfill only changes new snapshot");
    check(t.sample(continent, {0, -16, 19}).density > 0, "backfill has finite reach");
}

void terrain_materials()
{
    auto const continent = plain();
    Terrain t;
    // Support the target layer from below so this test isolates tool occlusion.
    t.edit(continent, {{-1, 0.25F, 1}, {1, 0.25F, 1}, 0.51F, 0, TerrainMaterial::Soil});
    t.edit(continent, {{-1, 1, 1}, {1, 1, 1}, 0.29F, 0, TerrainMaterial::Soil});
    t.edit(continent, {{0, 1.5F, 1}, {0, 1.5F, 1}, 0.26F, 0, TerrainMaterial::Rock});
    TerrainEdit brush{{0, 2, 1}, {0, 0.75F, 1}, 1, 1};
    t.edit(continent, brush);
    t.edit(continent, brush);
    check(t.sample(continent, {0, 6, 4}).material == TerrainMaterial::Rock, "hard rock intact");
    check(t.sample(continent, {0, 4, 4}).material == TerrainMaterial::Soil,
          "soil protected by rock");
    check(t.sample(continent, {-3, 4, 4}).material == TerrainMaterial::Air, "exposed soil removed");
    brush.power = 10;
    t.edit(continent, brush);
    check(t.sample(continent, {0, 4, 4}).material == TerrainMaterial::Air,
          "strong tool breaks through");
}

void terrain_surface()
{
    auto const continent = plain();
    Terrain t;
    t.edit(continent, tunnel);
    auto seam = [&](int x) {
        std::set<std::pair<float, float>> vertices;
        for (auto const &tri : t.surface(continent, {x, -1, 0})) {
            auto const normal = glm::cross(tri.b - tri.a, tri.c - tri.a);
            check(glm::dot(normal, normal) > 0, "nondegenerate surface");
            for (auto p : {tri.a, tri.b, tri.c})
                if (p.x == 0 && p.y < -1) {
                    check(glm::dot(normal, glm::vec3{0, -4, 4} - p) > 0, "outward tunnel normals");
                    auto const smooth = t.surface_normal(continent, p);
                    check(glm::dot(smooth, glm::normalize(glm::vec3{0, -4, 4} - p)) > 0.99F,
                          "interpolated normals follow the rounded passage at a chunk boundary");
                    vertices.emplace(p.y, p.z);
                }
        }
        return vertices;
    };
    auto right = seam(0);
    check(!right.empty() && right == seam(-1),
          "shared seam samples match across negative boundary");
}

void tunnel_collision()
{
    auto const continent = plain();
    Terrain t;
    t.edit(continent, tunnel);
    WorldCollision collision{continent, {}, {}, &t};
    auto const support =
        collision.support_below({0, -4, 4}, std::numeric_limits<float>::max(), 0.3F);
    check(support && support->height < -5, "unbounded drop finds tunnel floor");
    auto const roof = collision.ceiling_above({0, -4, 4}, 2, 0.3F);
    check(roof && *roof < -2.8F, "tunnel ceiling");
    check(collision.camera_fraction({0, -4, 4}, {1, -4, 4}, 0.1F) == 1,
          "camera travels underground");
    check(collision.camera_fraction({0, -4, 4}, {0, 2, 4}, 0.1F) < 0.2F, "camera stopped by roof");
    glm::vec3 p{0, support->height, 4};
    CharacterBody body{};
    CharacterMotion motion{collision, body, p};
    check(motion.on_ground(), "character rests inside tunnel");
    motion.request_jump();
    float const bottom = p.y;
    float top = bottom;
    for (int i = 0; i < 60; ++i) {
        motion.update(1.F / 60, collision, body, p, {0, 0, 0});
        top = std::max(top, p.y);
    }
    check(top > bottom && top + body.height <= *roof + 0.002F, "jump blocked by cave roof");
    check(motion.on_ground() && std::abs(p.y - bottom) < 0.002F, "jump lands on original floor");
    auto const moved = collision.move(p, {0, 4}, body.half_width, body.height);
    check(moved.z < 5.2F, "cannot walk through cave wall");
}

void terrain_backfill()
{
    auto const continent = plain();
    Terrain t;
    TerrainEdit brush{{-1, 0, 2}, {1, 0, 2}, 1.25F, 10};
    t.edit(continent, brush);
    auto const lip = WorldCollision{continent, {}, {}, &t}.terrain_below({0, 1, 3.5F}, 2, 0);
    check(lip && lip->height < 0 && lip->height > -Terrain::spacing,
          "the flat exterior rolls down into the cut within the top cell");
    check(t.edit(continent, brush).empty(), "repeating the cut does not erode the rim");
    brush.fill = TerrainMaterial::Soil;
    t.edit(continent, brush);
    for (auto const &[a, b, c] : t.surface(continent, {0, -1, 0}))
        check(std::min({a.y, b.y, c.y}) >= 0, "no internal sheet at coincident brush boundaries");
}

void pit_rim()
{
    auto const continent = plain(64);
    CharacterBody const body;
    for (glm::vec3 center : {glm::vec3{-3.5F, -0.25F, 65}, glm::vec3{-3.25F, -0.5F, 65}}) {
        Terrain terrain;
        terrain.edit(continent, {center, center, 0.5F, 10});
        WorldCollision const collision{continent, {}, {}, &terrain};
        // Replay the reported contact, including the residual substep of a 60 Hz tick.
        constexpr float speed = 9.095309F;
        constexpr float tick = 1.F / 60;
        glm::vec3 p{-3.176876F, 0, 64.800255F + speed * tick};
        CharacterMotion motion{collision, body, p};
        for (int i = 0; i < 12; ++i) {
            motion.update(tick, collision, body, p, {0, 0, -speed});
            if (i == 0)
                check(motion.on_ground() && std::abs(p.y) < 0.0001F,
                      "the footprint still rests on the flat lip of the pit");
            check(collision.can_stand(p, body.half_width, body.height),
                  "a step across a cut rim must leave the body clear of the wall");
        }
        check(p.z < 64, "the character crosses the rim");
    }

    // A diagonal slide can begin closer to the bank than the contact gap.
    Terrain terrain;
    glm::vec3 const center{-3.25F, -0.5F, 65};
    terrain.edit(continent, {center, center, 1.5F, 10});
    WorldCollision const collision{continent, {}, {}, &terrain};
    glm::vec3 const direction(std::cos(4.97), 0, std::sin(4.97));
    auto p = glm::vec3{center.x, 0, center.z} - direction * 2.F;
    CharacterMotion motion{collision, body, p};
    for (int i = 0; i < 40; ++i) {
        motion.update(0.01666666F, collision, body, p, direction * 9.F);
        check(collision.can_stand(p, body.half_width, body.height),
              "sliding along a bank preserves clearance");
    }
}

void ridge_traversal()
{
    auto const continent = Continent::make_present();
    WorldCollision const collision{continent};
    CharacterBody body;
    glm::vec3 p{183, 0, 70};
    CharacterMotion motion{collision, body, p};
    for (int i = 0; i < 220; ++i) {
        if (i % 53 == 0)
            motion.request_jump();
        motion.update(1.F / 60, collision, body, p, {9, 0, 0});
        check(collision.can_stand(p, body.half_width, body.height),
              "jumping uphill leaves a legal next step");
    }
    check(p.x > 210 && p.y > 3, "the character makes progress up the slope");
}

void cave_traversal()
{
    // Keep the mouth and ridge fixed so the two glancing contact cases
    // continue to exercise the same geometry if the demo continent changes.
    Continent const continent{
        ContinentData{.origin = {160, 64},
                      .tile_size = 16,
                      .tiles = std::vector(6, std::vector<TileData>(10)),
                      .spawn = {170, 0, 100},
                      .patches = {},
                      .blocks = {},
                      .locations = {},
                      .roads = {},
                      .hills = {{{240, -125}, 52, 16, glm::vec2{240, 190}, 7}},
                      .tunnels = {{{184, 2, 100}, {296, 2, 100}, 2.25F}}}};
    WorldCollision const collision{continent};
    // A tall body can clear the ridge even when its entire footprint spans the tunnel.
    check(collision.can_stand({240, 17, 100}, 18, 108), "clear above the ridge");
    auto const summit = collision.support_below({240, 37, 100}, 42, 18);
    check(summit && std::abs(summit->height - 16) < 0.001F,
          "long downward sweep finds the ridge before the tunnel");
    auto const roof = collision.ceiling_above({240, 2, 100}, 10, 1);
    check(roof && *roof > 3 && *roof < 5, "wide sweep detects the tunnel ceiling");
    CharacterBody body;
    for (int k : {18, 50, 74}) {
        float const offset = 0.1F * k - 5;
        glm::vec3 p{196, 0, 100 + offset};
        auto const floor = collision.terrain_below(p + glm::vec3(0, 5, 0), 10, body.half_width);
        check(floor.has_value(), "approach has a floor");
        p.y = floor->height;
        CharacterMotion motion{collision, body, p};
        for (int i = 0; i < 200; ++i) {
            if (i % 47 == 22)
                motion.request_jump();
            motion.update(1.F / 60, collision, body, p, {9, 0, -offset * 0.55F});
            check(collision.can_stand(p, body.half_width, body.height),
                  "grazing the cave mouth must preserve clearance");
        }
        if (k == 50)
            check(p.x > 220 && p.y < 2, "centre route enters the tunnel");
    }
}

void terrain_generated()
{
    auto const world = Continent::make_present();
    Terrain const terrain;
    WorldCollision collision{world};
    check(terrain.empty(), "authored caves require no edited Bricks");
    auto const floor = collision.support_below({240, 2, 100}, 4);
    auto const exterior = world.exterior({240, 100}).value();
    auto const top = collision.support_below({240, exterior.height + 1, 100}, 3);
    auto const ceiling = collision.ceiling_above({240, 2, 100}, 4, 0);
    check(floor && ceiling && top && ceiling.value() - floor->height > 3 && top->height > *ceiling,
          "unmodified world supports a tunnel and a hill at the same XZ");
    check(collision.can_stand({240, floor->height, 100}, 0.3F, 1.8F),
          "natural cave floor is walkable");
}

void terrain_stability()
{
    auto const continent = plain();
    Terrain t;
    for (float x : {-1.F, 1.F})
        t.edit(continent, {{x, 0, 2}, {x, 2, 2}, 0.2F, 0, TerrainMaterial::Rock});
    t.edit(continent, {{-1, 2, 2}, {1, 2, 2}, 0.2F, 0, TerrainMaterial::Rock});
    t.edit(continent, {{-1, 1, 2}, {-1, 1, 2}, 0.4F, 10});
    check(t.sample(continent, {0, 8, 8}).material == TerrainMaterial::Rock,
          "one pillar supports the bridge");
    t.edit(continent, {{1, 1, 2}, {1, 1, 2}, 0.4F, 10});
    check(t.sample(continent, {0, 8, 8}).material == TerrainMaterial::Air,
          "cutting last support drops bridge");
    bool landed = false;
    for (int y = 0; y < 8; ++y)
        landed |= t.sample(continent, {0, y, 8}).material == TerrainMaterial::Rock;
    check(landed, "disconnected rock lands below");
    t.edit(continent, {{4, 2, 3}, {4, 2, 3}, 0.18F, 0, TerrainMaterial::Sand});
    check(t.sample(continent, {16, 0, 12}).material == TerrainMaterial::Sand,
          "unsupported sand settles on ground");
}

void terrain_simulation()
{
    GameSimulation simulation{Save{fixtures / "saves/01"}, dialog_catalog, fixtures};
    auto const before = simulation.snapshot();
    simulation.edit_terrain({{-1, -4, 4}, {1, -4, 4}, 0.75F, 10});
    simulation.edit_terrain({{0, -5, 4}, {0, -4, 4}, 0.35F, 0, TerrainMaterial::Soil});
    auto const saved = simulation.save_data().get();
    auto const after = simulation.presentation_snapshot();
    check(before->terrain.empty() &&
              after.terrain.sample(simulation.continent(), {0, -16, 16}).material ==
                  TerrainMaterial::Soil &&
              after.terrain.sample(simulation.continent(), {-4, -16, 16}).material ==
                  TerrainMaterial::Air,
          "simulation applies both edits in order");
    check(saved.session.terrain.value() == after.terrain.records(),
          "tick publishes same edits to view and save");
}

void terrain_save()
{
    TestSaveSlot slot;
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    auto const previous = capture_world(world);
    world.edit_terrain(tunnel);
    auto const current = capture_world(world);
    check(previous.terrain.empty() && !current.terrain.empty(), "snapshots isolate edits");
    Save::write(slot.directory(), world.snapshot());
    GameWorld restored{Save{slot.directory()}, dialog_catalog, fixtures};
    check(restored.terrain().records() == current.terrain.records(),
          "terrain survives binary world round trip");
    check(restored.terrain().sample(restored.continent(), {-1, -16, 16}).density > 0,
          "restored tunnel open");
    auto const binary = slot.directory() / "terrain.bin";
    auto const metadata = slot.directory() / "session.yaml";
    auto const saved = world.snapshot();
    auto const size = std::filesystem::file_size(binary);
    check(size > 16, "edited terrain has a binary payload");
    auto reject = [&] {
        try {
            Save unexpected{slot.directory()};
        }
        catch (Error const &error) {
            check(std::string_view(error.what()).contains("terrain"),
                  "diagnostic identifies terrain");
            return;
        }
        check(false, "damaged binary must not silently reset the terrain");
    };
    std::filesystem::resize_file(binary, size - 1);
    reject();
    std::filesystem::remove(binary);
    reject();
    {
        std::ofstream legacy{metadata};
        rfl::yaml::write(saved.session, legacy);
    }
    Save const legacy{slot.directory()};
    check(legacy.terrain().records() == current.terrain.records(),
          "legacy YAML preserves all edits");
    Save::write(slot.directory(), legacy.data());
    check(Save{slot.directory()}.terrain().records() == current.terrain.records(),
          "resaving migrates legacy terrain");
    auto cleared = legacy.data();
    cleared.session.terrain.value().clear();
    Save::write(slot.directory(), cleared);
    check(Save{slot.directory()}.terrain().empty(), "overwriting a slot clears old edits");
}

void water_cycle()
{
    auto land = plain();
    Terrain terrain;
    terrain.edit(land, {{0, 0, 0}, {0, -1, 0}, 1, 10});
    terrain.edit(land, {{-2, -4, 0}, {2, -4, 0}, 0.75F, 10});
    Hydrology h;
    h.load(land, terrain, {});
    auto initial = h.save();
    auto total = [](WaterState const &s) {
        double amount = s.vapor;
        for (auto v : s.runoff)
            amount += v;
        for (auto const &c : s.columns)
            amount += c.depth * Terrain::spacing * Terrain::spacing;
        return amount;
    };
    h.update(land, terrain, 39.5F);
    auto wet = h.surface();
    // The pit floor is at -2 m. Direct rainfall must wet it without
    // supplying the quarter metre previously diverted from the entire tile.
    check(wet->raining && wet->depth_at({0, -2.F, 0}) > 0 && wet->depth_at({0, -1.75F, 0}) == 0,
          "direct rainfall wets the pit floor without flooding it");
    check(wet->depth_at({0, -4.5F, 0}) == 0, "rock keeps the lower cave dry");
    check(std::abs(total(h.save()) - total(initial)) < 0.001,
          "rain transfers water from the atmosphere");
    auto const vapor = h.save().vapor;
    h.update(land, terrain, 30);
    check(!h.surface()->raining && h.save().vapor > vapor,
          "evaporation replenishes the atmosphere");
    // Start the flooding case with a reservoir filled to -0.25 m.
    // Rain alone cannot supply that volume in one shower.
    auto pool = h.save();
    pool.columns.clear();
    for (int x = -4; x <= 4; ++x)
        for (int z = -4; z <= 4; ++z) {
            int y = 0;
            while (terrain.sample(land, {x, y - 1, z}).density >= 0)
                --y;
            if (y < -1)
                pool.columns.push_back({x, y, z, (-1 - y) * Terrain::spacing});
        }
    h.load(land, terrain, pool);
    check(h.surface()->depth_at({0, -1.75F, 0}) > 0 && h.surface()->depth_at({0, -4.5F, 0}) == 0,
          "the full reservoir stays above intact rock");
    terrain.edit(land, {{0, -1, 0}, {0, -4, 0}, 0.6F, 10});
    h.reshape(land, terrain);
    h.update(land, terrain, 4);
    check(h.surface()->depth_at({0, -4.5F, 0}) > 0, "opening the shaft floods the lower chamber");
    check(wet->depth_at({0, -4.5F, 0}) == 0, "older snapshots remain dry");
    auto saved = h.save();
    Hydrology restored;
    restored.load(land, terrain, saved);
    h.update(land, terrain, 2.5F);
    restored.update(land, terrain, 2.5F);
    check(h.save().columns == restored.save().columns, "water resumes deterministically");
}

void dry_excavation()
{
    auto land = plain();
    Terrain t;
    Hydrology h;
    h.load(land, t, {});
    h.update(land, t, 41);
    auto prior = h.save();
    check(!h.surface()->raining && prior.runoff.front() > 0, "fixture retains runoff after rain");
    t.edit(land, {{0, 0, 0}, {0, -1, 0}, 1, 10});
    h.reshape(land, t);
    h.update(land, t, 10);
    check(h.surface()->columns.empty(), "a new pit cannot collect yesterday's rain from the basin");
    h.update(land, t, 90);
    check(h.surface()->raining && !h.surface()->columns.empty(), "an open pit catches new rain");
    double volume = 0;
    for (auto const &c : h.surface()->columns)
        volume += c.depth * Terrain::spacing * Terrain::spacing;
    check(volume < 0.001, "two seconds of direct rain cannot deliver a whole catchment's runoff");
}

void spring_source()
{
    Continent land{ContinentData{
        .origin = {-32, -32},
        .tile_size = 16,
        .tiles = std::vector(4, std::vector<TileData>(4)),
        .spawn = {10, 0, 10},
        .patches = {},
        .blocks = {},
        .locations = {},
        .roads = {},
        .rivers = {{{0, -6}, {0, 0}, 1.75F, 1.25F, 0.02F}, {{0, 0}, {0, 6}, 1.75F, 1.25F}}}};
    Terrain t;
    Hydrology h;
    h.load(land, t, {});
    auto state = h.save();
    state.columns.clear();
    state.runoff = {0.01};
    h.load(land, t, state);
    h.update(land, t, .25F);
    check(std::ranges::any_of(h.surface()->velocity, [](auto v) { return glm::length(v) > 0; }),
          "a discharging source transports water into adjacent cells");
    check(h.surface()->springs.size() == 1, "a charged spring emits during a dry spell");
    for (auto c : h.surface()->columns)
        check(c.z * Terrain::spacing < -5, "channel joints cannot replenish an empty river");
    check(std::abs(h.save().runoff.front() - .005) < 1e-7,
          "spring discharge is debited from storage");
    h.update(land, t, 1);
    check(h.surface()->springs.empty() && h.save().runoff.front() == 0,
          "an exhausted spring stops");
    h.update(land, t, 21);
    check(h.surface()->raining && !h.surface()->springs.empty(),
          "rain recharges a depleted source");
    t.edit(land, {{0, -1.25F, -6}, {0, 0, -6}, 1.5F, 10, TerrainMaterial::Rock});
    h.reshape(land, t);
    h.update(land, t, .5F);
    check(!h.surface()->damp.empty(), "water displaced by fill leaves a damp bank");
    check(h.surface()->springs.empty(),
          "backfill seals the vent instead of lifting it onto the dam");
}

void mountain_stream()
{
    // An empty channel proves the water travelled all the way from the spring.
    Continent land{ContinentData{.origin = {-32, -32},
                                 .tile_size = 16,
                                 .tiles = std::vector(4, std::vector<TileData>(4)),
                                 .spawn = {22, 0, 22},
                                 .patches = {},
                                 .blocks = {},
                                 .locations = {},
                                 .roads = {},
                                 .hills = {{{0, 0}, 12, 8, glm::vec2{-1, 0}, 2}},
                                 .rivers = {{{0, 0}, {4, 0}, 1.6F, 1.4F, 0.06F, {8, 6}},
                                            {{4, 0}, {9, 0}, 1.6F, 1.4F, 0, {6, 1}},
                                            {{9, 0}, {12, 0}, 1.6F, 1.4F, 0, {1, 0}},
                                            {{12, 0}, {16, 0}, 1.6F, 1.4F}}}};
    Terrain terrain;
    check(Terrain::relief(land, {0, 0}) > 6 && Terrain::relief(land, {12, 0}) < 0,
          "a high spring cuts a shallow bed into the summit");
    WorldCollision collision{land};
    auto const crossing = collision.terrain_below({4, 9, 0}, 10, 0);
    check(crossing && std::abs(crossing->height - Terrain::relief(land, {4, 0})) < .01F,
          "the physical stream bed follows the sloping channel");
    Hydrology h;
    WaterState initial{.vapor = 0, .runoff = {6.0}};
    h.load(land, terrain, initial);
    h.update(land, terrain, 1);
    auto const start = h.surface();
    check(start->springs.size() == 1 && start->springs[0].y > 6 &&
              std::ranges::all_of(start->columns, [](auto c) { return c.y > 0; }),
          "only the elevated vent supplies an empty stream");
    Hydrology stepped;
    stepped.load(land, terrain, h.save());
    h.update(land, terrain, 79);
    for (int i = 0; i < 316; ++i)
        stepped.update(land, terrain, 0.25F);
    check(stepped.save().columns == h.save().columns &&
              stepped.surface()->rapids == h.surface()->rapids,
          "publishing intermediate water surfaces preserves downhill flow and rapids");
    check(std::ranges::any_of(h.surface()->columns,
                              [](auto c) { return c.x >= 48 && c.y < 0 && c.depth > .005F; }),
          "water reaches the lowland reach without prefilling downstream");
    check(!h.surface()->rapids.empty(), "downhill transfers create rapids");
}

void divert_river()
{
    Continent land{ContinentData{.origin = {-32, -32},
                                 .tile_size = 16,
                                 .tiles = std::vector(4, std::vector<TileData>(4)),
                                 .spawn = {10, 0, 10},
                                 .patches = {},
                                 .blocks = {},
                                 .locations = {},
                                 .roads = {},
                                 .rivers = {{{0, -6}, {0, 6}, 1.75F, 1.25F}},
                                 .seed = 42}};
    Terrain t;
    Hydrology h;
    h.load(land, t, {});
    check(h.surface()->depth_at({0, -1, -3}) > 0, "river starts wet");
    t.edit(land, {{-2, -.5F, 0}, {2, -.5F, 0}, 1.F, 10, TerrainMaterial::Rock});
    t.edit(land, {{0, -1, -3}, {5, -1, -3}, 1.1F, 10});
    h.reshape(land, t);
    h.update(land, t, 9);
    check(h.surface()->depth_at({4, -2.F, -3}) > 0, "river reaches the new lower outlet");
    check(h.surface()->depth_at({0, -.5F, 0}) == 0, "a filled dam displaces water");
    t.edit(land, {{2, -1, -5}, {2, -1, -1}, 1.5F, 10, TerrainMaterial::Rock});
    h.reshape(land, t);
    h.update(land, t, 5);
    check(h.surface()->depth_at({4, -2.F, -3}) > 0, "sealing a branch leaves standing water");
}

void foundation_failure()
{
    Continent land{ContinentData{
        .origin = {-32, -32},
        .tile_size = 16,
        .tiles = std::vector(4, std::vector<TileData>(4)),
        .spawn = {10, 0, 10},
        .patches = {},
        .blocks =
            {{{0, 0, 0}, {4, 2, 1}, ContinentSurface::Stone, true, false, BlockShape::Box, 1},
             {{0, 2, 0}, {4, 2.5F, 4}, ContinentSurface::Wood, true, true, BlockShape::Box, 1},
             {{5, 0, 0}, {6, 2, 1}, ContinentSurface::Stone, true, false, BlockShape::Box, 2}},
        .locations = {},
        .roads = {},
        .foundations = {{{{0, 0}, {4, 4}}, 0}, {{{5, 0}, {6, 1}}, 0}}}};
    Terrain t;
    t.edit(land, {{.5F, 0, .5F}, {.5F, -.5F, .5F}, .6F, 10});
    check(!t.collapsed(1), "a single missing corner does not destroy a house");
    WorldCollision before{land, {}, {}, &t};
    t.edit(land, {{2, 0, 2}, {2, -1, 2}, 2.1F, 10});
    WorldCollision after{land, {}, {}, &t};
    check(t.collapsed(1) && !t.collapsed(2), "collapse is local to an unsupported building");
    check(!before.can_stand({1, 0, .5F}, .2F, 1.8F) && after.can_stand({1, 0, .5F}, .2F, 1.8F),
          "wall is gone in the new snapshot");
    check(!after.ceiling_above({3, 1, 3}, 2, .2F) && !after.can_stand({5.5F, 0, .5F}, .2F, 1.8F),
          "roof disappears with its walls but adjacent buildings remain");
    t.edit(land, {{2, 0, 2}, {2, -1, 2}, 2.1F, 10, TerrainMaterial::Soil});
    check(t.collapsed(1), "backfill cannot resurrect the building");
}

void landscape_save()
{
    TestSaveSlot slot;
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    auto const &f = world.continent().foundations().front();
    auto const center = (f.bounds.min + f.bounds.max) * .5F;
    auto const p = glm::vec3(center.x, f.bottom, center.y);
    float const radius = glm::length(f.bounds.max - f.bounds.min) * .48F;
    world.edit_terrain({p, p, radius, 10});
    check(world.terrain().collapsed(1), "excavated building falls");
    world.update(0.375F, {});
    auto const saved = world.snapshot();
    Save::write(slot.directory(), saved);
    GameWorld restored{Save{slot.directory()}, dialog_catalog, fixtures};
    check(restored.terrain().ruins() == world.terrain().ruins(),
          "collapsed buildings survive save");
    check(restored.water()->columns == world.water()->columns, "wet intervals survive save");
    restored.update(.125F, {});
    world.update(.125F, {});
    check(restored.water()->columns == world.water()->columns,
          "fractional water clock survives save");
}

} // namespace tests
