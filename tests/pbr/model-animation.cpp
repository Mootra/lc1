#include "capture.hpp"
#include "lc1/scene/gpu-model.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "lc1/scene/model-definition.hpp"
#include "tests.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace tests::pbr {
void model_animation_test(lc1::Device const &device)
{
    lc1::scene::GpuModel const model{
        device, [] {
            std::vector<lc1::Vertex> vertices{
                {.position = {-0.3F, -0.3F, 0}, .normal = {0, 0, 1}, .uv = {0, 0}},
                {.position = {0.3F, -0.3F, 0}, .normal = {0, 0, 1}, .uv = {1, 0}},
                {.position = {0.3F, 0.3F, 0}, .normal = {0, 0, 1}, .uv = {1, 1}},
                {.position = {-0.3F, 0.3F, 0}, .normal = {0, 0, 1}, .uv = {0, 1}}};
            std::vector<lc1::scene::Mesh> meshes;
            meshes.emplace_back(vertices, std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
            meshes.emplace_back(std::move(vertices), std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
            return lc1::scene::ModelDefinition::Source{
                std::move(meshes),
                {{.mesh_index = 0},
                 {.parent_index = 0, .transform = {.translation = {-1, 0, 0}}, .mesh_index = 0},
                 {.transform = {.translation = {100, 0, 0}}, .mesh_index = 1}},
                {{.name = "Move",
                  .channels = {
                      {.times = {0, 1}, .values = std::vector<glm::vec3>{{0, 0, 0}, {2, 0, 0}}}}}}};
        }()};
    auto const &definition = model.definition();
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, vk::SampleCountFlagBits::e1};
    auto frame = renderer.make_frame_resources(static_cast<std::uint32_t>(definition.draw_count()));
    lc1::scene::FpsCamera camera;
    camera.set_position({0, 0, 4});
    camera.look_at({0, 0, 0});
    lc1::MaterialInfo material;
    material.parameters.base_color_factor = {0, 0, 0, 1};
    material.parameters.emissive_factor = {2, 0, 0};
    lc1::scene::Scene instance;
    lc1::scene::Scene other;
    auto *body = instance.add_model({.asset = &model, .material = &material});
    auto *other_body = other.add_model({.asset = &model, .material = &material});
    body->state.casts_shadow = false;
    body->state.depth_bias = true;
    auto const snapshot = instance.draws();
    check(!snapshot[0].casts_shadow && snapshot[0].depth_bias,
          "model draw extraction preserves shadow and depth bias flags");
    body->state.world_transform[3].x = 5;
    check(snapshot[0].model_matrix[3].x == 0 && instance.draws()[0].model_matrix[3].x == 5,
          "draw snapshots retain their submitted world transforms");
    body->state.visible = false;
    check(instance.draws().empty() && instance.draw_count() == 3,
          "hidden models retain their expanded draw capacity");
    body->state.visible = true;
    body->state.world_transform = glm::mat4{1};
    body->state.casts_shadow = true;
    body->state.depth_bias = false;
    auto render = [&](lc1::scene::Scene const &current) {
        auto const draws = current.draws();
        check(current.draw_count() == 3, "scene capacity counts repeated mesh nodes");
        check(draws.size() == 3 && draws[0].mesh == draws[1].mesh,
              "model nodes must share uploaded geometry while retaining independent transforms");
        check(model.meshes().size() == 2 && draws[0].mesh == &model.meshes()[0] &&
                  draws[2].mesh == &model.meshes()[1],
              "GPU model uploads every mesh and preserves definition mesh indices");
        return capture(device, renderer, frame, camera, current);
    };
    body->state.play_animation(0, false);
    other_body->state.play_animation(0, false);
    near(render(instance).center().r, 2, "animated node initially covers the center");
    instance.update_animations(1);
    near(render(instance).center().r, 0.24F, "animated hierarchy leaves the center uncovered");
    near(render(other).center().r, 2, "shared model instance keeps its own pose on the GPU");
    body->state.play_animation(0, false);
    near(render(instance).center().r, 2, "restarting animation restores rendered geometry");
}
} // namespace tests::pbr
