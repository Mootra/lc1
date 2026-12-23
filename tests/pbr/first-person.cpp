#include "capture.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "tests.hpp"
#include "world.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <thread>

namespace tests::pbr {
void first_person_test(lc1::Device const &device)
{
    auto world = load_world();
    auto state = lc1::capture_world(world);
    auto presentation = make_presentation(device, world, state, {}, lc1::PlayerId{1});
    // Changing the observer must exercise the view mask without changing terrain residency.
    auto const focus = state.player(lc1::PlayerId{1}).pose.position();
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!presentation.update(0, {.map_focus = focus})) {
        check(std::chrono::steady_clock::now() < deadline, "first-person terrain did not settle");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto const capacity = presentation.object_capacity();
    lc1::Renderer renderer{device, {vk::Format::eR8G8B8A8Unorm}, vk::SampleCountFlagBits::e4};
    std::array frames{renderer.make_frame_resources(capacity),
                      renderer.make_frame_resources(capacity)};
    for (auto const &actor : state.characters) {
        state.players.at(lc1::PlayerId{1}).character_id = lc1::CharacterId{actor.keyid};
        presentation.update(0, {.map_focus = focus});
        auto const complete = presentation.scene().draws();
        presentation.update(0, {.first_person = true, .map_focus = focus});
        auto const concealed = presentation.scene().draws();
        check(complete.size() == concealed.size() && presentation.object_capacity() == capacity,
              "first person retains complete scene and frame capacity");
        lc1::scene::Scene observer;
        observer.add_model(presentation.character_model(actor.keyid));
        auto const body = observer.draws();
        auto const masked = [](auto const &draw) { return draw.view_index_count.has_value(); };
        auto const hidden = [](auto const &draw) { return draw.view_index_count == 0; };
        auto const head = actor.equipment.find(lc1::EquipmentType::Head);
        int const helmet =
            head != actor.equipment.end() && head->second == lc1::game::iron_helmet.keyid;
        for (auto const &draw : concealed) {
            if (masked(draw))
                check(draw.casts_shadow,
                      "view-hidden geometry still casts shadows and contributes to GI");
        }
        check(std::ranges::any_of(body,
                                  [](auto const &draw) {
                                      return draw.view_index_count &&
                                             *draw.view_index_count <
                                                 draw.mesh->triangle_count() * 3;
                                  }) &&
                  !std::ranges::all_of(body, hidden),
              "each imported character hides head triangles and retains body triangles");
        check(std::ranges::count_if(concealed, masked) ==
                      std::ranges::count_if(body, masked) + helmet &&
                  std::ranges::count_if(concealed, hidden) ==
                      std::ranges::count_if(body, hidden) + helmet,
              "only the observer's head geometry and equipped helmet are masked");
        lc1::scene::FpsCamera camera;
        camera.set_zfar(12800);
        camera.set_aspect_ratio(4.0F / 3.0F);
        auto const eye = presentation.observer_eye_transform();
        auto const position = glm::vec3{eye[3]};
        camera.set_position(position);
        camera.look_at(position + glm::normalize(glm::vec3{eye * glm::vec4{0, 0, -1, 0}}));
        auto const image =
            capture(device, renderer, frames[actor.keyid % 2], camera, presentation.scene(),
                    {.width = 800, .height = 600}, presentation.output());
        save_capture(image, std::format("artifacts/first-person-{}.ppm", actor.keyid));
        presentation.update(0, {.map_focus = focus});
        check(std::ranges::none_of(
                  presentation.scene().draws(),
                  [](auto const &draw) { return draw.view_index_count.has_value(); }),
              "third person restores all meshes and the observer helmet");
    }
    device.wait_idle();
}
} // namespace tests::pbr
