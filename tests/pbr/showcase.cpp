#include "capture.hpp"
#include "lc1/game/camera/oblique-camera-controller.hpp"
#include "lc1/game/continent/view.hpp"
#include "lc1/game/debug/pbr-showcase.hpp"
#include "lc1/game/physics/world-collision.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "lc1/vk/resources/gpu-font.hpp"
#include "tests.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iostream>
#include <utility>

namespace tests::pbr {
void showcase_test(lc1::Device const &device)
{
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Srgb}, vk::SampleCountFlagBits::e4};
    auto const blocks = lc1::demo::PbrShowcase::spawn_blocks();
    // Preserve the exhibit reference geometry independently of the patrol scenario.
    auto const continent = lc1::Continent::make_prototype(blocks, /*with_patrol_house=*/false);
    {
        lc1::demo::ShowcasePresentation exhibit{device, continent};
        lc1::scene::Scene attached;
        std::vector<lc1::scene::SceneLight *> sources;
        exhibit.attach(attached, sources);
        check(exhibit.animated(), "enabled showcase starts animated");
        exhibit.update(0, true);
        check(!exhibit.animated(), "showcase motion pauses independently");
    }
    for (int z = -25; z <= 25; z += 2)
        check(lc1::WorldCollision{continent}.can_stand(continent.spawn() + glm::vec3{0, 0, z}, 0.3F,
                                                       1.8F),
              "showcase obstructs the main road");
    check(!lc1::WorldCollision{continent}.can_stand(continent.spawn() + glm::vec3{-13, 0, 15}, 0.3F,
                                                    1.8F),
          "showcase pedestal has no static collision");
    std::array<std::uint8_t, 4> const pixel{255, 255, 255, 255};
    lc1::GpuTexture white{device, {.width = 1, .height = 1}, pixel, lc1::TextureColorSpace::Srgb};
    lc1::ContinentView terrain{device, white, continent};
    lc1::demo::PbrShowcase scene{device, continent.spawn()};
    // Panel lettering is world text; the same view is captured with and without it.
    lc1::GpuFont font{
        device, lc1::text::GlyphAtlas{"runtime/client/assets/fonts/LiberationSans-Regular.ttf"}};
    lc1::TextFrameInput const text{
        .font = &font, .world = {scene.labels().begin(), scene.labels().end()}, .screen = {}};
    std::vector<lc1::scene::Model> draws{terrain.draw_items().begin(), terrain.draw_items().end()};
    auto const offset = draws.size();
    draws.insert(draws.end(), scene.draws().begin(), scene.draws().end());
    auto frame = renderer.make_frame_resources(static_cast<std::uint32_t>(draws.size()));
    lc1::scene::FpsCamera camera;
    camera.set_zfar(800);
    lc1::ObliqueCameraController camera_controller{continent.spawn()};
    camera_controller.apply(camera);
    std::vector lights{lc1::scene::to_light(
        lc1::scene::DirectionalLight{.base = {.color = {1, 0.95F, 0.9F}, .intensity = 0.3F},
                                     .direction = glm::normalize(glm::vec3{-1, -1, -1})})};
    lights.insert(lights.end(), scene.lights().begin(), scene.lights().end());
    auto save = [&](Capture const &result, char const *path, float exposure = 1.0F) {
        check_tone_map(result, exposure, true);
        save_capture(result, path);
    };
    lc1::scene::Scene gi_scene;
    std::vector<lc1::scene::Model *> gi_models;
    for (auto const &draw : draws)
        gi_models.push_back(gi_scene.add_model(draw));
    for (auto const &light : lights)
        gi_scene.add_light(light);
    auto timed_scene = [&](double &elapsed) {
        return capture(device, renderer, frame, camera, gi_scene, {.width = 800, .height = 600}, {},
                       vk::Format::eR8G8B8A8Srgb, {}, &elapsed);
    };
    double elapsed = 0;
    for (int i = 0; i < 4; ++i)
        timed_scene(elapsed);
    double direct_ms = 0;
    for (int i = 0; i < 8; ++i) {
        timed_scene(elapsed);
        direct_ms += elapsed / 8;
    }
    save(timed_scene(elapsed), "artifacts/ddgi-disabled.ppm");
    gi_scene.set_diffuse_gi(lc1::scene::DiffuseGi{.center = continent.spawn() + glm::vec3{0, 6, 0},
                                                  .sky_radiance = {0.08F, 0.105F, 0.14F}});
    timed_scene(elapsed);
    auto const initial_ms = elapsed;
    for (int i = 0; i < 16; ++i)
        timed_scene(elapsed);
    double gi_ms = 0;
    for (int i = 0; i < 8; ++i) {
        timed_scene(elapsed);
        gi_ms += elapsed / 8;
    }
    save(timed_scene(elapsed), "artifacts/ddgi-enabled.ppm");
    save(capture(device, renderer, frame, camera, gi_scene, {.width = 800, .height = 600},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/ddgi-daylight.ppm", 2.0F);
    auto const overview_camera = camera;
    camera.set_position(continent.spawn() + glm::vec3{-6, 1.65F, 4});
    camera.look_at(continent.spawn() + glm::vec3{-6, 0, 12});
    save(capture(device, renderer, frame, camera, gi_scene, {.width = 1200, .height = 800},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-ground.ppm", 2.0F);
    camera.set_position({-72, 1.2F, 110});
    camera.look_at({-82, 0.12F, 107.5F});
    save(capture(device, renderer, frame, camera, gi_scene, {.width = 1200, .height = 800},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-roadside.ppm", 2.0F);
    for (auto const &batch : terrain.grass_batches())
        gi_models[batch.draw_index]->state.visible = false;
    auto const bare_road =
        capture(device, renderer, frame, camera, gi_scene, {.width = 1200, .height = 800},
                {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb);
    save(bare_road, "artifacts/pbr-grass-zero.ppm", 2.0F);
    for (auto const &batch : terrain.grass_batches())
        gi_models[batch.draw_index]->state.visible = true;
    auto const grassy_road =
        capture(device, renderer, frame, camera, gi_scene, {.width = 1200, .height = 800},
                {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb);
    save(grassy_road, "artifacts/pbr-grass-full.ppm", 2.0F);
    check(bare_road.output != grassy_road.output, "grass density must change the rendered scene");
    for (auto const &batch : terrain.grass_batches())
        gi_models[batch.draw_index]->state.visible = batch.level <= 4;

    camera.set_position({-93, 0.65F, 108});
    camera.look_at({-95.4F, 0.1F, 105.5F});
    save(capture(device, renderer, frame, camera, gi_scene, {.width = 1200, .height = 800},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-roadside-detail.ppm", 2.0F);
    camera = overview_camera;
    gi_scene.set_diffuse_gi(lc1::scene::DiffuseGi{.center = continent.spawn() + glm::vec3{0, 6, 0},
                                                  .emissive_lighting = true});
    for (int i = 0; i < 128; ++i)
        timed_scene(elapsed);
    save(timed_scene(elapsed), "artifacts/ddgi-zero-sky.ppm");
    lc1::scene::Scene led_scene;
    for (auto const &draw : draws)
        led_scene.add_model(draw);
    // Explicit disable resets the shared renderer's previous daylight history.
    capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600});
    led_scene.set_diffuse_gi(lc1::scene::DiffuseGi{.center = continent.spawn() + glm::vec3{0, 6, 0},
                                                   .emissive_lighting = true});
    for (int i = 0; i < 32; ++i)
        capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600});
    ddgi_candidate_tests(device, frame);
    auto previous_led =
        capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600});
    float maximum_led_delta = 0;
    for (int i = 0; i < 32; ++i) {
        auto current_led =
            capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600});
        for (std::size_t pixel = 0; pixel < current_led.hdr.size(); ++pixel)
            for (int c = 0; c < 3; ++c)
                maximum_led_delta =
                    std::max(maximum_led_delta,
                             std::abs(current_led.hdr[pixel][c] - previous_led.hdr[pixel][c]));
        previous_led = std::move(current_led);
    }
    std::cout << "Static LED showcase maximum frame delta: " << maximum_led_delta << std::endl;
    check(maximum_led_delta < 0.005F, "static LED showcase must not flash across probe updates");
    save(capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/ddgi-led-only.ppm", 2.0F);
    camera.set_position(continent.spawn() + glm::vec3{-13, 3.3F, 28});
    camera.look_at(continent.spawn() + glm::vec3{-13, 1.2F, 15});
    save(capture(device, renderer, frame, camera, led_scene, {.width = 800, .height = 600},
                 {.exposure = 2.0F}, vk::Format::eR8G8B8A8Srgb),
         "artifacts/ddgi-led-near.ppm", 2.0F);
    camera = overview_camera;
    std::cout << "GPU scene 800x600, " << vk::to_string(renderer.sample_count()) << ": direct "
              << direct_ms << " ms, DDGI steady " << gi_ms << " ms, DDGI initialization "
              << initial_ms << " ms\n";
    for (int i = 0; i < 8; ++i)
        capture(device, renderer, frame, camera, lights, draws, {.width = 1200, .height = 800}, {},
                vk::Format::eR8G8B8A8Srgb);
    auto const overview =
        capture(device, renderer, frame, camera, lights, draws, {.width = 1200, .height = 800}, {},
                vk::Format::eR8G8B8A8Srgb, text);
    check(std::ranges::any_of(overview.hdr, [](auto p) { return p.r > 1; }),
          "showcase has no HDR emission");
    auto const unlettered = capture(device, renderer, frame, camera, lights, draws,
                                    {.width = 1200, .height = 800}, {}, vk::Format::eR8G8B8A8Srgb);
    check(overview.output != unlettered.output, "panel lettering is missing from the scene");
    save(overview, "artifacts/pbr-showcase.ppm");
    check(frame.ray_scene.draw_indices().size() ==
              static_cast<std::size_t>(std::ranges::count_if(
                  draws,
                  [](auto const &draw) { return draw.state.visible && draw.state.casts_shadow; })),
          "printed exhibit labels must not cast duplicate shadows");
    camera.set_position(continent.spawn() + glm::vec3{13, 1.8F, 33});
    camera.look_at(continent.spawn() + glm::vec3{13, 2.9F, 15});
    save(capture(device, renderer, frame, camera, lights, draws, {.width = 1000, .height = 750}, {},
                 vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-transforms.ppm");
    camera.set_position(continent.spawn() + glm::vec3{-13, 8, 4});
    camera.look_at(continent.spawn() + glm::vec3{-13, 1, -9});
    save(capture(device, renderer, frame, camera, lights, draws, {.width = 1000, .height = 600}, {},
                 vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-normals.ppm");
    // Check a ground-level view and actual emission-only rendering in the same world.
    camera.set_position(continent.spawn() + glm::vec3{-13, 3.3F, 34});
    camera.look_at(continent.spawn() + glm::vec3{-13, 2.5F, 15});
    save(capture(device, renderer, frame, camera, {}, draws, {.width = 800, .height = 500}, {},
                 vk::Format::eR8G8B8A8Srgb),
         "artifacts/pbr-emission.ppm");
    scene.update(1.0F);
    std::copy(scene.draws().begin(), scene.draws().end(), draws.begin() + offset);
    capture(device, renderer, frame, camera, lights, draws, {.width = 127, .height = 81}, {},
            vk::Format::eR8G8B8A8Srgb);
}
} // namespace tests::pbr
