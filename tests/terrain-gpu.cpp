#include "lc1/game/continent/continent.hpp"
#include "lc1/game/continent/view.hpp"
#include "lc1/image.hpp"
#include "lc1/platform/window.hpp"
#include "lc1/vk/core/instance.hpp"
#include "lc1/vk/core/loader.hpp"
#include "lc1/vk/presentation/surface.hpp"
#include "pbr/capture.hpp"
#include "render-device.hpp"
#include "support/check.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <string_view>
#include <thread>

int main(int argc, char **argv)
{
    using namespace lc1;
    bool const water_only = argc == 2 && std::string_view{argv[1]} == "--water";
    if (argc != 1 && !water_only) {
        std::cerr << "usage: lc1_terrain_gpu_tests [--water]\n";
        return 1;
    }
    VulkanLoader loader;
    Window window{64, 64, "terrain GPU tests"};
    glfwHideWindow(window.handle());
    auto extensions = window.required_instance_extensions();
    extensions.push_back(vk::EXTDebugUtilsExtensionName);
    Instance instance{loader, std::move(extensions), {"VK_LAYER_KHRONOS_validation"}};
    instance.setup_debug_messenger();
    Surface surface{instance, window};
    auto device = test::make_render_device(instance, *surface.raii());
    GpuTexture white{device, Image::load_from_file("runtime/assets/textures/prototype-white.png"),
                     TextureColorSpace::Srgb};
    Continent const world{ContinentData{
        .origin = {-32, -32},
        .tile_size = 16,
        .tiles = std::vector(4, std::vector<TileData>(4)),
        .spawn = {0, 0, 0},
        .patches = {},
        .blocks =
            {
                {{9, 0, 9}, {11, 9, 11}, ContinentSurface::Stone, true, false, BlockShape::Box, 1},
                {{8, 9, 8},
                 {12, 11, 12},
                 ContinentSurface::Roof,
                 true,
                 false,
                 BlockShape::GableX,
                 1},
            },
        .regions = {{RegionId{1}, "Plain", RegionType::Plain}},
        .locations = {},
        .roads = {},
        .foundations = {{{{9, 9}, {11, 11}}, 0}},
    }};
    ContinentView view{device, white, world};
    scene::Scene scene;
    std::vector<scene::Model *> placements;
    for (auto const &draw : view.draw_items())
        placements.push_back(scene.add_model(draw));
    Terrain terrain;
    auto minimum = [&]() { return placements.front()->asset->meshes().front().bounds()[0].y; };
    tests::check(minimum() == 0, "flat initial mesh");
    terrain.edit(world, {{-1, 0, 2}, {1, 0, 2}, 1.25F, 10});
    view.sync_terrain(scene, terrain, placements);
    tests::check(minimum() < -1, "GPU geometry includes trench");
    terrain.edit(world, {{-1, 0, 2}, {1, 0, 2}, 1.25F, 0, TerrainMaterial::Soil});
    view.sync_terrain(scene, terrain, placements);
    tests::check(minimum() > -0.1F, "backfill replaces trench");
    // Probe the fixture's tower, not the maximum height of overlapping
    // landscape batches whose bounds also include distant mountains.
    auto tower_visible = [&] {
        return std::ranges::any_of(placements, [](auto const *m) {
            if (!m->state.visible || !m->state.local_bounds)
                return false;
            auto const origin = glm::vec3(m->state.world_transform[3]);
            auto const &[lo, hi] = *m->state.local_bounds;
            return origin.x + lo.x <= 10 && origin.x + hi.x >= 10 && origin.z + lo.z <= 10 &&
                   origin.z + hi.z >= 10 && origin.y + hi.y >= 9;
        });
    };
    tests::check(tower_visible(), "tower is present before excavation");
    auto collapsed = terrain;
    collapsed.edit(world, {{10, 0, 10}, {10, -1, 10}, 1.5F, 10});
    view.sync_terrain(scene, collapsed, placements);
    tests::check(!tower_visible(), "undermining the foundation removes the whole tower");
    view.sync_terrain(scene, terrain, placements);
    tests::check(tower_visible(), "restoring a pre-collapse snapshot restores the building");

    // A strip crosses the negative/positive X page boundary. A camera at 45 degrees
    // can see its centre only at the specified height. Unlit water attenuates a white sky.
    {
        scene::Scene pools;
        pools.set_sky(scene::Sky{.color = {1, 1, 1}});
        Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, vk::SampleCountFlagBits::e1};
        auto frame = renderer.make_frame_resources(8);
        scene::FpsCamera camera;
        auto transmission = [&](float height) {
            camera.set_position({-0.125F, height + 2, 2});
            camera.look_at({-0.125F, height, 0});
            auto const pixel = tests::pbr::capture(device, renderer, frame, camera, pools).center();
            return pixel.r;
        };
        auto covered = [&](float height) { return transmission(height) < 0.95F; };
        auto low = std::make_shared<WaterSurface>();
        for (int x = -2; x <= 1; ++x) {
            low->columns.push_back({x, -16, 0, 0.5F});
            low->exposed.push_back(false);
            low->columns.push_back({x, 0, 0, 0.5F});
            low->exposed.push_back(true);
        }
        view.sync_water(pools, low);
        tests::check(covered(-3.5F) && covered(0.5F) && !covered(1.5F),
                     "separate cave and outdoor pools cover the chunk seam");
        float const shallow = transmission(.5F);
        tests::check(shallow > 0 && shallow < transmission(1.5F),
                     "shallow water transmits the background");
        auto high = std::make_shared<WaterSurface>(*low);
        for (auto &column : high->columns)
            if (column.y == 0)
                column.depth = 2.5F;
        view.sync_water(pools, high);
        view.sync_water(pools, high, WaterSurface::step_seconds / 2);
        tests::check(covered(1.5F) && !covered(0.5F) && covered(-3.5F),
                     "only the rising surface moves through the halfway level");
        view.sync_water(pools, high, WaterSurface::step_seconds / 2);
        tests::check(covered(2.5F) && !covered(1.5F), "water reaches the published level");
        tests::check(transmission(2.5F) > 0 && transmission(2.5F) < shallow,
                     "deeper water transmits less light");
        view.sync_water(pools, {});
    }
    if (water_only) {
        device.wait_idle();
        std::cout << "Water surface GPU tests passed\n";
        return 0;
    }
    Continent const hills{ContinentData{.origin = {-32, -32},
                                        .tile_size = 16,
                                        .tiles = std::vector(4, std::vector<TileData>(4)),
                                        .spawn = {-24, 0, -24},
                                        .patches = {},
                                        .blocks = {},
                                        .locations = {},
                                        .roads = {},
                                        .hills = {{{0, 0}, 16, 8}},
                                        .tunnels = {{{-12, 2, 4}, {12, 2, 4}, 2.25F}}}};
    ContinentView hillside{device, white, hills};
    scene::Scene hill_scene;
    placements.clear();
    for (auto const &draw : hillside.draw_items())
        placements.push_back(hill_scene.add_model(draw));
    hillside.sync_terrain(hill_scene, {}, placements);
    tests::check(minimum() < -0.2F, "generated passage is present before any player edit");
    auto const present = Continent::make_present();
    using Clock = std::chrono::steady_clock;
    auto const full_start = Clock::now();
    {
        ContinentView full{device, white, present};
        scene::Scene full_scene;
        std::vector<scene::Model *> all;
        for (auto const &draw : full.draw_items())
            all.push_back(full_scene.add_model(draw));
        full.sync_terrain(full_scene, {}, all);
        std::cout << "full terrain ms="
                  << std::chrono::duration<double, std::milli>(Clock::now() - full_start).count()
                  << std::endl;
    }
    auto const stream_start = Clock::now();
    ContinentView mainland{device, white, present, present.spawn()};
    scene::Scene live;
    placements.clear();
    for (auto const &draw : mainland.draw_items())
        placements.push_back(live.add_model(draw));
    Terrain edits;
    mainland.stream(live, edits, placements, present.spawn());
    std::cout << "initial stream ms="
              << std::chrono::duration<double, std::milli>(Clock::now() - stream_start).count()
              << std::endl;
    // Buildings in this batch have foundations below ground. Inspect only
    // the ground material, whose asset is replaced when the pit changes.
    auto const ground = placements.front()->material;
    // The western page also contains the riverbed. Probe the eastern half of the pit.
    auto const trench = [ground](scene::Model const *m) {
        auto const origin = m->state.world_transform[3];
        if (m->material != ground || !m->state.local_bounds)
            return false;
        auto const &[lo, hi] = *m->state.local_bounds;
        return origin.x + lo.x <= 0 && origin.z + lo.z <= 32 && origin.x + hi.x > 0 &&
               origin.z + hi.z >= 32 && lo.y < -0.6F;
    };
    tests::check(std::ranges::none_of(placements, trench), "spawn starts without a pit");
    auto sync = [&](TerrainEdit brush) {
        auto start = Clock::now();
        edits.edit(present, brush);
        auto mid = Clock::now();
        mainland.stream(live, edits, placements, present.spawn());
        auto end = Clock::now();
        std::cout << "edit ms=" << std::chrono::duration<double, std::milli>(mid - start).count()
                  << " mesh sync ms="
                  << std::chrono::duration<double, std::milli>(end - mid).count() << '\n';
    };
    for (int pass = 0; pass < 5; ++pass) {
        sync({{0, 0, 32}, {0, 0, 32}, 0.75F, 5});
        tests::check(std::ranges::any_of(placements, trench),
                     "present terrain includes the edited pit");
        sync({{0, 0, 32}, {0, 0, 32}, 0.75F, 0, TerrainMaterial::Soil});
        tests::check(std::ranges::none_of(placements, trench),
                     "present terrain replaces the filled pit");
    }
    // A streamed-out excavation must come back from the current snapshot on return.
    sync({{0, 0, 32}, {0, 0, 32}, 0.75F, 5});
    auto travel = [&](glm::vec3 position, bool expect_pit) {
        auto const until = std::chrono::steady_clock::now() + std::chrono::seconds{30};
        do {
            mainland.stream(live, edits, placements, position);
            if (std::ranges::any_of(placements, trench) == expect_pit)
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        } while (std::chrono::steady_clock::now() < until);
        tests::check(false, "streamed ground did not follow observer");
    };
    travel({-750, 0, -600}, false);
    travel(present.spawn(), true);
    mainland.set_grass_density(0);
    auto const bare = live.draws().size();
    mainland.set_grass_density(8);
    tests::check(live.draws().size() > bare, "streamed grass responds to density");
    Hydrology water;
    water.load(present, edits, {});
    auto const dry = live.draws().size();
    mainland.sync_water(live, water.surface());
    tests::check(live.draws().size() > dry, "river surface enters the scene");
    std::array<double, 20> water_ms{};
    for (auto &ms : water_ms) {
        water.update(present, edits, WaterSurface::step_seconds);
        auto const start = Clock::now();
        mainland.sync_water(live, water.surface(), WaterSurface::step_seconds);
        ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    std::ranges::sort(water_ms);
    std::cout << "water sync CPU columns=" << water.surface()->columns.size()
              << " median_ms=" << water_ms[water_ms.size() / 2] << " max_ms=" << water_ms.back()
              << '\n';
    mainland.sync_water(live, {});
    tests::check(live.draws().size() == dry,
                 "replacing and draining water leaves no stale surface");

    device.wait_idle();
    std::cout << "Terrain GPU mesh replacement passed\n";
}
