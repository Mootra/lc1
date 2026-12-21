#include "capture.hpp"
#include "lc1/game/character/character-model.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "tests.hpp"
#include "world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iostream>

namespace tests::pbr {
void xinyuehu_test(lc1::Device const &device)
{
    auto world = load_world();
    auto state = lc1::capture_world(world);
    auto presentation =
        make_presentation(device, world, state,
                          {.exposure = 4, .encoding = lc1::OutputEncoding::Srgb}, lc1::PlayerId{1});
    presentation.update(0, {});
    auto &npc = *std::ranges::find(state.characters, 11U, &lc1::CharacterSnapshot::keyid);
    auto const &display = presentation.character_model(11);
    lc1::scene::Scene isolated;
    auto const scale =
        world.character(lc1::CharacterId{11}).model_config().transform.value().scale.value();
    auto *model = isolated.add_model({.asset = display.asset, .material = display.material});
    model->state.world_transform =
        glm::scale(glm::mat4{1}, glm::vec3{1 / scale[0], 1 / scale[1], 1 / scale[2]});
    isolated.add_light(lc1::scene::to_light(
        lc1::scene::DirectionalLight{.base = {.color = {1, 0.95F, 0.9F}, .intensity = 5},
                                     .direction = glm::normalize(glm::vec3{-1, -1, 1})}));
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, vk::SampleCountFlagBits::e1};
    auto frame = renderer.make_frame_resources(static_cast<std::uint32_t>(isolated.draw_count()));
    lc1::scene::FpsCamera camera;
    camera.set_fov_y(45);
    camera.set_aspect_ratio(4.0F / 3.0F);
    camera.set_position({2.1F, 1.3F, -3.3F});
    camera.look_at({0, 0.85F, 0});
    std::filesystem::create_directories("artifacts");
    for (auto const *name : {"Idle", "Walk", "Run"}) {
        npc.moving = std::string_view{name} != "Idle";
        npc.running = std::string_view{name} == "Run";
        presentation.update(0, {});
        auto playback = display.state.playback();
        check(playback && display.state.definition().animations()[playback->animation].name == name,
              "Xinyuehu selects configured locomotion clips");
        model->state.play_animation(playback->animation, true);
        auto const start = isolated.draws();
        isolated.update_animations(std::string_view{name} == "Idle" ? 1.0F : 0.3F);
        auto const animated = isolated.draws();
        glm::vec3 lo{1e9F}, hi{-1e9F};
        for (auto const &draw : animated)
            for (auto const &vertex : *draw.skinned_vertices) {
                auto const p = glm::vec3{draw.model_matrix * glm::vec4{vertex.position, 1}};
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
        check(hi.y > 1.5F && hi.y < 2.0F && lo.y > -0.1F,
              "Xinyuehu source-scale skin stays upright with feet near the ground");
        bool changed = false;
        for (std::size_t mesh = 0; mesh < start.size(); ++mesh)
            for (std::size_t v = 0; v < start[mesh].skinned_vertices->size(); ++v)
                changed |= glm::length((*start[mesh].skinned_vertices)[v].position -
                                       (*animated[mesh].skinned_vertices)[v].position) > 0.001F;
        check(changed, "Xinyuehu skeleton deforms visible geometry");
        save_capture(capture(device, renderer, frame, camera, isolated,
                             {.width = 960, .height = 720}, presentation.output()),
                     std::format("artifacts/xinyuehu-{}.ppm", name).c_str());
    }
}

void giantess_test(lc1::Device const &device)
{
    auto world = load_world();
    auto state = lc1::capture_world(world);
    auto presentation =
        make_presentation(device, world, state,
                          {.exposure = 4, .encoding = lc1::OutputEncoding::Srgb}, lc1::PlayerId{1});
    presentation.update(0, {});
    auto const &giant = world.character(lc1::CharacterId{10});
    auto &initial_state = *std::ranges::find(state.characters, 10U, &lc1::CharacterSnapshot::keyid);
    auto const &display = presentation.character_model(giant.id().value);
    check(!display.asset->skins().empty(), "giantess retains the imported skin and skeleton");
    auto selected_clip = [&]() -> std::string_view {
        auto const playback = display.state.playback();
        check(playback.has_value(), "giantess has active animation playback");
        return display.state.definition().animations()[playback->animation].name;
    };
    check(selected_clip() == "Idle", "stationary giantess breathes in idle");
    initial_state.moving = true;
    presentation.update(0, {});
    check(selected_clip() == "Walk", "moving snapshot selects the walk cycle");
    initial_state.running = true;
    presentation.update(0, {});
    check(selected_clip() == "Run", "running snapshot selects the run cycle");
    initial_state.moving = false;
    initial_state.running = false;
    ++initial_state.nod_sequence;
    presentation.update(0, {});
    check(selected_clip() == "Wave", "action snapshot selects the greeting");
    presentation.update(3, {});
    presentation.update(0, {});
    check(selected_clip() == "Idle", "finished greeting returns to idle");
    initial_state.crouch_amount = 0.5F;
    presentation.update(0, {});
    check(selected_clip() == "Crouch", "partial crouch selects the baked pose");
    auto const halfway = display.state.playback()->time;
    initial_state.crouch_amount = 0.25F;
    presentation.update(0, {});
    check(display.state.playback()->time < halfway, "release reverses the crouch pose smoothly");
    initial_state.crouch_amount = 1;
    presentation.update(0, {});
    check(selected_clip() == "Crouch", "held Ctrl keeps the full crouch pose");
    initial_state.crouch_amount = 0;
    presentation.update(0, {});
    check(selected_clip() == "Idle", "standing resumes idle without replaying crouch");

    {
        auto const giant = lc1::CharacterId{10};
        auto &giant_character = world.character(giant);
        giant_character.set_proportions(world.continent(),
                                        {.scale = 1.5F, .leg_height_scale = 1.75F});
        state = lc1::capture_world(world);
        presentation.update(0, {});
        auto const &giant_model = presentation.character_model(giant.value);
        auto const waist = *giant_model.state.definition().find_node("腰");
        auto const head = *giant_model.state.definition().find_node("頭");
        auto const matrices = giant_model.state.model_matrices();
        auto const waist_height = matrices[waist][3].y;
        auto const head_height = matrices[head][3].y;
        for (int frame = 0; frame < 5; ++frame)
            presentation.update(0, {});
        auto const repeated = giant_model.state.model_matrices();
        check(std::abs(repeated[waist][3].y - waist_height) < 0.01F &&
                  std::abs(repeated[head][3].y - head_height) < 0.01F,
              "live leg proportions do not accumulate across render frames");
        check(std::abs(glm::length(glm::vec3{giant_model.state.world_transform[0]}) - 1.5F) <
                  0.0001F,
              "full body scale reaches the production character instance");
        giant_character.set_proportions(world.continent(), {});
        state = lc1::capture_world(world);
        presentation.update(0, {});
        check(giant_model.state.model_matrices()[head][3].y < head_height,
              "resetting leg proportions restores the original animated rig");
    }

    auto &giant_state =
        *std::ranges::find(state.characters, giant.id().value, &lc1::CharacterSnapshot::keyid);
    {
        auto const original_pose = giant_state.pose;
        auto const &model = presentation.character_model(10);
        auto const shoulder = *model.state.definition().find_node("右腕");
        auto const elbow = *model.state.definition().find_node("右ひじ");
        auto const wrist = *model.state.definition().find_node("右手首");
        auto const tip = *model.state.definition().find_node("右人差指先");
        giant_state.pointing = true;
        for (float yaw : {0.0F, 90.0F, -135.0F}) {
            giant_state.pose.world_transform.rotation.y = yaw;
            for (auto const direction :
                 {glm::vec3{1, 1, -1}, glm::vec3{-1, -2, 1}, glm::vec3{1, 0, 0}}) {
                giant_state.point_direction = glm::normalize(direction);
                presentation.update(0, {});
                auto const matrices = model.state.model_matrices();
                for (auto const &[from, to] :
                     std::array{std::pair{shoulder, elbow}, std::pair{elbow, wrist},
                                std::pair{wrist, tip}}) {
                    auto const segment = glm::normalize(glm::vec3{
                        model.state.world_transform * (matrices[to][3] - matrices[from][3])});
                    check(glm::dot(segment, giant_state.point_direction) > 0.999F,
                          "production pointing follows camera yaw and pitch independently of body "
                          "yaw");
                }
            }
        }
        giant_state.pointing = false;
        giant_state.pose = original_pose;
        presentation.update(0, {});
    }

    {
        giant_state.prone_amount = 1;
        presentation.update(0, {});
        auto const &pose = presentation.character_model(10).state;
        check(pose.playback() &&
                  pose.playback()->animation == *pose.definition().find_animation("Prone"),
              "production prone state selects the prone animation");
        giant_state.prone_amount = 0;
        presentation.update(0, {});
    }

    // Review the animation at source scale, independent of user-tuned giant size
    // and distance fog. Production presentation above verifies gameplay selection.
    lc1::scene::Scene isolated;
    auto *model = isolated.add_model({.asset = display.asset, .material = display.material});
    model->state.world_transform = glm::scale(
        glm::mat4{1}, glm::vec3{1.0F / giant.model_config().transform.value().scale.value()[0]});
    isolated.add_light(lc1::scene::to_light(
        lc1::scene::DirectionalLight{.base = {.color = {1, 0.95F, 0.9F}, .intensity = 3},
                                     .direction = glm::normalize(glm::vec3{-1, -1, 1})}));
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, vk::SampleCountFlagBits::e1};
    auto frame = renderer.make_frame_resources(static_cast<std::uint32_t>(isolated.draw_count()));
    lc1::scene::FpsCamera camera;
    camera.set_zfar(150);
    camera.set_fov_y(50);
    camera.set_aspect_ratio(4.0F / 3.0F);
    camera.set_position({22, 12, -40});
    camera.look_at({0, 10, 0});
    std::filesystem::create_directories("artifacts");
    {
        model->state.play_animation(*model->state.definition().find_animation("Prone"), false);
        model->state.update_animation(0.7F);
        camera.set_position({22, 12, -28});
        camera.look_at({0, 2, 0});
        auto const prone = capture(device, renderer, frame, camera, isolated,
                                   {.width = 960, .height = 720}, presentation.output());
        save_capture(prone, "artifacts/remiel-prone.ppm");
        camera.set_position({22, 12, -40});
        camera.look_at({0, 10, 0});
    }
    {
        auto const clip = *model->state.definition().find_animation("Idle");
        model->state.play_animation(clip, true);
        lc1::RemielMotion motion{model->state.definition()};
        auto world_transform = model->state.world_transform;
        motion.update(model->state, world_transform, 1.0F / 60, false, false, false, {0, 0, -1}, 0);
        auto const joint = *model->state.definition().find_node("左胸");
        auto const rest = model->state.local_transforms()[joint].translation;
        auto const still = capture(device, renderer, frame, camera, isolated,
                                   {.width = 960, .height = 720}, presentation.output());
        // Move the inertial anchor while holding the render placement fixed, isolating
        // soft tissue deformation from camera and whole-character movement.
        world_transform[3].y += 0.06F;
        motion.restore(model->state);
        motion.update(model->state, world_transform, 1.0F / 60, false, false, false, {0, 0, -1}, 0);
        check(glm::length(model->state.local_transforms()[joint].translation - rest) > 0.01F,
              "real Remiel weighted joint responds to acceleration");
        auto const displaced = capture(device, renderer, frame, camera, isolated,
                                       {.width = 960, .height = 720}, presentation.output());
        std::size_t changed = 0;
        for (std::size_t pixel = 0; pixel < displaced.output.size(); pixel += 4)
            if (displaced.output[pixel] != still.output[pixel] ||
                displaced.output[pixel + 1] != still.output[pixel + 1] ||
                displaced.output[pixel + 2] != still.output[pixel + 2])
                ++changed;
        check(changed > 20, "real Remiel secondary motion reaches rendered skin and shadows");
        save_capture(displaced, "artifacts/remiel-secondary-motion.ppm");
        motion.restore(model->state);
        motion.update(model->state, world_transform, 0, false, false, true, {0, 0, -1}, 0);
        auto const finger = *model->state.definition().find_node("右中指２");
        check(std::abs(model->state.local_transforms()[finger].rotation.z) > 0.5F,
              "point gesture independently curls the middle finger");
        auto const pointed = model->state.model_matrices();
        auto const shoulder = *model->state.definition().find_node("右腕");
        auto const elbow = *model->state.definition().find_node("右ひじ");
        auto const wrist = *model->state.definition().find_node("右手首");
        auto const tip = *model->state.definition().find_node("右人差指先");
        for (auto const &[from, to] : std::array{std::pair{shoulder, elbow},
                                                 std::pair{elbow, wrist}, std::pair{wrist, tip}}) {
            auto const direction = glm::normalize(glm::vec3{pointed[to][3] - pointed[from][3]});
            check(glm::dot(direction, glm::vec3{0, 0, -1}) > 0.999F,
                  "Remiel arm and index point straight ahead in corrected model space");
        }
        auto const pointing = capture(device, renderer, frame, camera, isolated,
                                      {.width = 960, .height = 720}, presentation.output());
        save_capture(pointing, "artifacts/remiel-pointing.ppm");
        motion.restore(model->state);
        motion.update(model->state, world_transform, 0, false, false, false, {0, 0, -1}, 0);
        check(std::abs(model->state.local_transforms()[finger].rotation.z) < 0.01F,
              "releasing pointing restores unanimated finger joints");

        // Exercise the actual production layer over locomotion and crouch changes.
        giant_state.moving = true;
        for (int frame_index = 0; frame_index < 60; ++frame_index) {
            giant_state.pose.world_transform.position.x += 0.01F;
            giant_state.crouch_amount = static_cast<float>(frame_index) / 60;
            presentation.update(1.0F / 60, {});
        }
        check(std::isfinite(presentation.character_model(10).state.model_matrices()[joint][3].y),
              "production Remiel layers remain finite through locomotion and crouching");
        giant_state.moving = false;
        giant_state.crouch_amount = 0;
    }
    for (auto const *name : {"Idle", "Walk", "Run", "Wave", "Crouch", "StandUp"}) {
        auto const clip = *model->state.definition().find_animation(name);
        model->state.play_animation(clip, false);
        isolated.update_animations(0);
        auto const start = capture(device, renderer, frame, camera, isolated,
                                   {.width = 960, .height = 720}, presentation.output());
        isolated.update_animations(model->state.definition().animations()[clip].duration() *
                                   (std::string_view{name} == "Crouch" ? 1.0F : 0.25F));
        auto const animated = capture(device, renderer, frame, camera, isolated,
                                      {.width = 960, .height = 720}, presentation.output());
        std::size_t changed = 0;
        for (std::size_t pixel = 0; pixel < animated.output.size(); pixel += 4)
            if (animated.output[pixel] != start.output[pixel] ||
                animated.output[pixel + 1] != start.output[pixel + 1] ||
                animated.output[pixel + 2] != start.output[pixel + 2])
                ++changed;
        check(changed > 100, std::format("{} visibly deforms the skinned character", name));
        save_capture(start, std::format("artifacts/giantess-{}-start.ppm", name).c_str());
        save_capture(animated, std::format("artifacts/giantess-{}.ppm", name).c_str());
    }
    model->state.play_animation(*model->state.definition().find_animation("Idle"), true);
    isolated.update_animations(0);
    auto const original = capture(device, renderer, frame, camera, isolated,
                                  {.width = 960, .height = 720}, presentation.output());
    lc1::apply_remiel_leg_height(model->state, 1.75F, 0);
    model->state.world_transform *= glm::scale(glm::mat4{1}, glm::vec3{1.25F});
    auto const stretched = capture(device, renderer, frame, camera, isolated,
                                   {.width = 960, .height = 720}, presentation.output());
    check(original.output != stretched.output,
          "live proportions visibly resize the skinned character");
    save_capture(original, "artifacts/giantess-proportions-original.ppm");
    save_capture(stretched, "artifacts/giantess-proportions-stretched.ppm");
    auto giant_preview = presentation.character_preview(lc1::CharacterId{10}, -20, 1);
    auto player_preview = presentation.character_preview(lc1::CharacterId{1}, -20, 1);
    auto const capacity = static_cast<std::uint32_t>(
        std::max(giant_preview.scene.draw_count(), player_preview.scene.draw_count()));
    std::array preview_frames{renderer.make_frame_resources(capacity),
                              renderer.make_frame_resources(capacity)};
    for (int cycle = 0; cycle < 3; ++cycle) {
        for (auto const target : {lc1::CharacterId{10}, lc1::CharacterId{1}}) {
            check(world.transfer_control(lc1::PlayerId{1}, target),
                  "preview regression transfers control");
            state = lc1::capture_world(world);
            presentation.update(0, {.first_person = true});
            auto portrait = presentation.character_preview(target, -20, 1);
            for (auto &slot : preview_frames) {
                double milliseconds = 0;
                auto const image = capture(device, renderer, slot, portrait.camera, portrait.scene,
                                           {.width = 512, .height = 768},
                                           {.exposure = 1.2F,
                                            .encoding = lc1::OutputEncoding::Srgb,
                                            .transparent_background = true},
                                           vk::Format::eR8G8B8A8Srgb, {}, &milliseconds);
                std::cout << "Preview switch character " << target.value << ": " << milliseconds
                          << " ms\n";
                check(image.output[3] == 0, "switched portrait retains transparent background");
            }
        }
    }
}

} // namespace tests::pbr
