#include "capture.hpp"
#include "lc1/scene/gpu-model.hpp"
#include "tests.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace tests::pbr {
void particle_render_test(lc1::Device const &device, vk::SampleCountFlagBits samples)
{
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, samples};
    std::array frames{renderer.make_frame_resources(1), renderer.make_frame_resources(1)};
    lc1::scene::FpsCamera camera;
    camera.set_position({0, 0, 2});
    camera.set_aspect_ratio(1);
    lc1::scene::Scene scene;
    scene.set_particles(
        {{.position = {0, 0, 0}, .size = {1, 1}, .radiance = {2, 0, 0}, .opacity = 0.5F}});
    auto const single = capture(device, renderer, frames[0], camera, scene);
    near(single.center().r, 1.12F, "transparent flame blends with the background", 0.025F);
    near(single.center().g, 0.21F, "alpha preserves the background green", 0.025F);
    near(single.center().b, 0.32F, "alpha preserves the background blue", 0.025F);
    scene.set_particles(
        {{.position = {0, 0, 0.3F}, .size = {1, 1}, .radiance = {0, 2, 0}, .opacity = 0.5F},
         {.position = {0, 0, 0}, .size = {1, 1}, .radiance = {2, 0, 0}, .opacity = 0.5F}});
    auto const ordered = capture(device, renderer, frames[0], camera, scene);
    near(ordered.center().r, 0.56F, "back particle remains visible through front particle", 0.03F);
    near(ordered.center().g, 1.105F, "front particle is composed last", 0.03F);
    auto reversed =
        std::vector<lc1::scene::Particle>{scene.particles().begin(), scene.particles().end()};
    std::ranges::reverse(reversed);
    scene.set_particles(std::move(reversed));
    auto const reordered = capture(device, renderer, frames[1], camera, scene);
    near(reordered.center().r, ordered.center().r,
         "particle sorting is independent of insertion order");
    // An opaque receiver in front must hide the particles even though particles do not write depth.
    std::array const vertices{
        lc1::Vertex{.position = {-2, -2, 0.5F}, .normal = {0, 0, 1}, .uv = {0, 0}},
        lc1::Vertex{.position = {2, -2, 0.5F}, .normal = {0, 0, 1}, .uv = {0, 0}},
        lc1::Vertex{.position = {2, 2, 0.5F}, .normal = {0, 0, 1}, .uv = {0, 0}},
        lc1::Vertex{.position = {-2, 2, 0.5F}, .normal = {0, 0, 1}, .uv = {0, 0}}};
    std::array<std::uint32_t, 6> const indices{0, 1, 2, 0, 2, 3};
    lc1::scene::GpuModel blocker{lc1::GpuMesh{device, std::span<lc1::Vertex const>{vertices},
                                              std::span<std::uint32_t const>{indices}}};
    lc1::MaterialInfo dark{};
    auto *placement = scene.add_model({.asset = &blocker, .material = &dark});
    near(capture(device, renderer, frames[0], camera, scene).center().r, 0,
         "opaque geometry occludes transparent particles");
    scene.remove_model(placement);
    scene.set_particles({{.size = {0.12F, 0.12F}, .radiance = {30, 8, 1}, .opacity = 1}});
    auto const no_bloom = capture(device, renderer, frames[0], camera, scene);
    auto const bloom = capture(device, renderer, frames[1], camera, scene,
                               {.width = 65, .height = 65}, {.bloom_strength = 0.3F});
    std::size_t halo_pixels = 0;
    for (std::size_t pixel = 0; pixel < bloom.hdr.size(); ++pixel) {
        near(bloom.hdr[pixel].r, no_bloom.hdr[pixel].r, "Bloom preserves linear HDR source");
        if (bloom.output[pixel * 4] > no_bloom.output[pixel * 4] + 2 &&
            no_bloom.hdr[pixel].r < 0.3F)
            ++halo_pixels;
    }
    check(halo_pixels > 10, "Bloom spreads HDR highlights onto neighboring pixels");
    capture(device, renderer, frames[1], camera, scene, {.width = 17, .height = 19},
            {.bloom_strength = 0.3F});
    capture(device, renderer, frames[1], camera, scene, {.width = 1, .height = 1},
            {.bloom_strength = 0.3F});
    auto const restored = capture(device, renderer, frames[1], camera, scene);
    near(restored.center().r, no_bloom.center().r, "Bloom can be disabled after frame-slot resize");
    device.wait_idle();
}

void fog_test(lc1::Device const &device, vk::SampleCountFlagBits samples)
{
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, samples};
    std::array frames{renderer.make_frame_resources(1), renderer.make_frame_resources(1)};
    std::array const vertices{
        lc1::Vertex{.position = {-500, -500, 0}, .normal = {0, 0, 1}, .uv = {0, 0}},
        lc1::Vertex{.position = {500, -500, 0}, .normal = {0, 0, 1}, .uv = {1, 0}},
        lc1::Vertex{.position = {500, 500, 0}, .normal = {0, 0, 1}, .uv = {1, 1}},
        lc1::Vertex{.position = {-500, 500, 0}, .normal = {0, 0, 1}, .uv = {0, 1}}};
    std::array<std::uint32_t, 6> const indices{0, 1, 2, 0, 2, 3};
    lc1::scene::GpuModel mesh{lc1::GpuMesh{device, std::span<lc1::Vertex const>{vertices},
                                           std::span<std::uint32_t const>{indices}}};
    lc1::MaterialInfo material{.parameters = {.emissive_factor = {2, 0, 0}}};
    lc1::scene::Scene scene;
    auto *model = scene.add_model({.asset = &mesh, .material = &material});
    lc1::scene::FpsCamera camera;
    camera.set_zfar(6000);
    auto const render = [&](float distance, std::size_t slot) {
        camera.set_position({0, 0, distance});
        return capture(device, renderer, frames[slot], camera, scene);
    };
    scene.set_fog(
        lc1::scene::DistanceFog{.radiance = {0.1F, 0.2F, 0.3F}, .start = 1500, .end = 3500});
    near(render(1000, 0).center().r, 2, "near geometry retains its full radiance");
    auto const middle = render(2500, 1).center();
    near(middle.r, 1.05F, "middle-distance geometry mixes fog in linear HDR");
    near(middle.g, 0.1F, "fog adds its own radiance before tone mapping");
    auto const far = render(4500, 0);
    for (int channel = 0; channel < 3; ++channel) {
        float const expected = scene.fog()->radiance[channel];
        near(far.center()[channel], expected, "far geometry converges to the fog color");
        near(far.hdr.front()[channel], glm::vec3{0.24F, 0.42F, 0.64F}[channel],
             "surface fog preserves the sky for a separate cloud layer");
    }
    model->state.visible = false;
    scene.set_particles(
        {{.position = {0, 0, 0}, .size = {500, 500}, .radiance = {2, 0, 0}, .opacity = 1}});
    auto const particle = render(4500, 1).center();
    near(particle.r, 0.1F, "distant particles do not shine through fog");
    near(particle.b, 0.3F, "distant particles share the geometry fog color");
    scene.set_particles({});
    model->state.visible = true;
    scene.set_fog(std::nullopt);
    near(render(4500, 0).center().r, 2, "turning fog off clears the previous frame setting");
    device.wait_idle();
}
} // namespace tests::pbr
