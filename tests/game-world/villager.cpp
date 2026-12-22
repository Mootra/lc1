#include "cases.hpp"
#include "game-world/fixture.hpp"
#include "lc1/game/debug/world-setup.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/world/world-snapshot.hpp"
#include <bitset>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>

namespace tests {
void village_residents()
{
    TestSaveSlot slot;
    auto data = lc1::Save{slot.directory()}.data();
    auto const continent = lc1::demo::make_continent(data.continent);
    data.parties.push_back(
        {.keyid = 4, .faction = 1, .leader = 6, .members = {7, 8, 9}, .captives = {}});
    auto const seed = data.characters.front();
    for (std::uint32_t id = 6; id <= 9; ++id) {
        auto record = seed;
        record.keyid = id;
        record.party = 4;
        record.model = lc1::ModelConfig{};
        auto const route = std::format("resident_{}", id);
        auto const position = lc1::demo::ambient_route(continent, route).front().position;
        record.x = position.x;
        record.y = position.y;
        record.z = position.z;
        record.patrol = true;
        if (id == 9)
            record.body = lc1::CharacterBody{.half_width = 2,
                                             .height = 12,
                                             .eye_height = 11,
                                             .step_height = 0.35F,
                                             .ground_snap_distance = 0.35F};
        data.characters.push_back(record);
        data.characters.back().patrol_route = route;
    }
    lc1::Save::write(slot.directory(), data);
    lc1::GameWorld world{lc1::Save{slot.directory()}, dialog_catalog, fixtures};
    check(world.character(lc1::CharacterId{9}).body().height == 12 &&
              world.character(lc1::CharacterId{9}).half_width() == 2,
          "authored giant body reaches gameplay collision dimensions");
    check(world.player(lc1::PlayerId{1}).body().height == 1.8F,
          "records without body settings retain standard proportions");
    world.character(lc1::CharacterId{8}).ai_controller()->set_order(lc1::CompanionOrder::None);
    lc1::Save::write(slot.directory(), world.snapshot());
    lc1::Save const saved{slot.directory()};
    world.load(saved);
    auto const &body = world.character(lc1::CharacterId{9}).body();
    check(body.height == 12 && body.half_width == 2 && body.eye_height == 11 &&
              body.step_height == 0.35F && body.ground_snap_distance == 0.35F,
          "giant body survives snapshot and seven-file save reload");
    for (std::uint32_t id = 6; id <= 9; ++id) {
        auto const &resident = world.character(lc1::CharacterId{id});
        auto const &state = saved.characters().at(id);
        check(glm::distance(resident.position(), glm::vec3{state.x, state.y, state.z}) < 0.01F,
              "village residents retain saved positions");
        check(resident.ai_controller()->patrolling() == (id != 8),
              "reload resumes individual patrols and preserves a stopped villager");
    }
}

void daily_routine()
{
    TestSaveSlot slot;
    auto data = lc1::Save{slot.directory()}.data();
    auto const map = lc1::Continent::load(data.continent);
    auto const &routine = map.routines().at("daily_200");
    auto worker = data.characters.front();
    worker.keyid = 200;
    worker.party = 40;
    worker.model = lc1::ModelConfig{};
    worker.patrol = true;
    worker.patrol_route = "daily_200";
    worker.x = routine.home.x;
    worker.y = 0;
    worker.z = routine.home.y;
    data.characters.push_back(worker);
    data.parties.push_back(
        {.keyid = 40, .faction = 1, .leader = 200, .members = {}, .captives = {}});
    lc1::Save::write(slot.directory(), data);
    lc1::GameWorld world{lc1::Save{slot.directory()}, dialog_catalog, fixtures};
    auto visit = [&](double hour, glm::vec2 destination) {
        world.set_local_hour(hour);
        auto const &resident = world.character(lc1::CharacterId{200});
        for (int i = 0; i < 600; ++i) {
            world.update(1.F / 60, {});
            auto const p = resident.position();
            if (glm::distance(glm::vec2{p.x, p.z}, destination) < 0.5F)
                return;
        }
        check(false, "resident reaches the scheduled stop on foot");
    };
    visit(9, routine.work);
    visit(12, routine.rest);
    lc1::Save::write(slot.directory(), world.snapshot());
    world.load(lc1::Save{slot.directory()});
    visit(17, routine.exchange);
    visit(22, routine.home);
}

void house_patrol_save()
{
    TestSaveSlot save;
    auto data = lc1::Save{save.directory()}.data();
    auto const example = data.session.example;
    for (auto &state : data.characters) {
        if (state.keyid != example)
            continue;
        state.x = 36;
        state.y = 7.8F;
        state.z = 23;
        state.patrol = true;
    }
    lc1::Save::write(save.directory(), data);
    lc1::GameWorld world{lc1::Save{save.directory()}, dialog_catalog, fixtures};
    check(find(world, example).position().y == 7.8F,
          "house patrol restores the saved floor without teleporting");
    bool descended = false;
    bool climbed_again = false;
    for (int frame = 0; frame < 60 * 160; ++frame) {
        update_world(world, 1.0F / 60.0F, {});
        auto const height = find(world, example).position().y;
        descended |= height < 0.7F;
        climbed_again |= descended && height > 7.7F;
    }
    check(descended && climbed_again,
          "world restores a multi-floor patrol and completes its return route");
    auto snapshot = world.snapshot();
    check(std::ranges::find(snapshot.characters, example, &lc1::SerializedCharacter::keyid)->patrol,
          "house patrol retains the existing save patrol flag");
}

void villager_activity(std::filesystem::path const &runtime,
                       std::filesystem::path const &save_template)
{
    using lc1::CharacterAnimation;
    constexpr lc1::CharacterId villager_id{12};
    TestSaveSlot save;
    auto data = lc1::Save{save_template}.data();
    std::string route_name;
    for (auto &character : data.characters) {
        if (character.keyid == villager_id.value)
            route_name = character.patrol_route.value();
        else
            character.model = lc1::ModelConfig{};
    }
    lc1::Save::write(save.directory(), data);
    lc1::GameWorld world{lc1::Save{save.directory()}, runtime / "dialogs/catalog.yaml",
                         runtime / "assets"};
    auto &villager = world.character(villager_id);
    auto const spawn = villager.position();
    auto const model =
        lc1::load_configured_model(villager.model_config(), runtime / "assets", villager.body());
    auto const &profile = villager.animation_motion();
    check(profile.has_value(), "villager loads its motion profile");
    auto const motion = *profile;
    // A second binding must reuse the clip table without inheriting the first actor's choice.
    {
        auto config = villager.model_config();
        auto const source = runtime / "assets" / config.path.value();
        auto const local = save.directory() / "actor.glb";
        auto const sidecar = save.directory() / "actor.motion.yaml";
        std::filesystem::copy_file(source, local);
        std::filesystem::copy_file(std::filesystem::path{source}.replace_extension(".motion.yaml"),
                                   sidecar);
        config.path = "actor.glb";
        lc1::AnimationMetadata metadata{save.directory()};
        auto const original = metadata.motion(config).value();
        std::filesystem::remove(local);
        auto const &walk = original[CharacterAnimation::Walk];
        config.animation_bindings.value()["Attack"] = walk.name;
        auto const rebound = metadata.motion(config).value();
        check(rebound[CharacterAnimation::Attack].name == walk.name &&
                  rebound[CharacterAnimation::Attack].duration == walk.duration,
              "another binding resolves against the same imported clips");
        std::filesystem::remove(sidecar);
        check(metadata.motion(config).has_value(),
              "a repeated binding reuses its resolved profile");
        metadata.clear();
        check(!metadata.motion(config), "a new load observes removed motion data");
    }

    constexpr auto action_count = static_cast<std::size_t>(CharacterAnimation::Action);
    std::bitset<action_count> seen;
    for (std::size_t slot = 0; slot < seen.size(); ++slot) {
        auto const action = static_cast<CharacterAnimation>(slot);
        auto const &name = motion[action].name;
        auto const index = model.definition().find_animation(name);
        check(index &&
                  model.definition().animations()[*index].duration() == (*profile)[action].duration,
              name);
    }
    auto const record = [&](lc1::Character const &character) {
        auto const animation = character.timed_animation();
        check(animation.has_value(), "villager publishes its animation clock");
        seen.set(static_cast<std::size_t>(animation->clip));
    };
    // Follow the authored route even when the save resumes between waypoints.
    auto const route = lc1::demo::ambient_route(world.continent(), route_name);
    auto const closest_stop = [&] {
        return std::ranges::min_element(route, {}, [&](auto const &point) {
            return glm::distance(villager.position(), point.position);
        });
    };
    auto const start = closest_stop();
    // Keep the original return tolerance, measured from the waypoint rather than a mid-route save.
    constexpr float return_tolerance = 1.5F;
    std::optional<glm::vec3> saved_position;
    bool returned = false;
    for (int tick = 0; tick < 60 * 100; ++tick) {
        world.update(1.0F / 60, {});
        record(villager);
        check(villager.attack_sequence() == 0, "patrolling villager never swings at itself");
        if (villager.moving())
            continue;
        auto const stop = closest_stop();
        if (stop != start && !saved_position) {
            // Save away from spawn so a reload that resets the NPC cannot pass.
            saved_position = villager.position();
            lc1::Save::write(save.directory(), world.snapshot());
        }
        else if (stop == start && saved_position &&
                 glm::distance(villager.position(), start->position) < return_tolerance) {
            returned = true;
            break;
        }
    }
    check(returned, "patrol visits another stop and comes back to its starting waypoint");
    if (std::ranges::any_of(route, [](auto const &point) { return point.wait_seconds > 0; }))
        check(seen.test(static_cast<std::size_t>(CharacterAnimation::Idle)),
              "a waiting villager plays the idle animation");
    if (std::ranges::any_of(route, &lc1::Waypoint::sprint))
        check(seen.test(static_cast<std::size_t>(CharacterAnimation::Sprint)),
              "a sprint leg requests the sprint animation");
    if (!std::ranges::all_of(route, &lc1::Waypoint::sprint))
        check(seen.test(static_cast<std::size_t>(CharacterAnimation::WalkStart)) &&
                  seen.test(static_cast<std::size_t>(CharacterAnimation::Walk)),
              "a walking leg starts walking and reaches the walk cycle");
    world.load(lc1::Save{save.directory()});
    check(glm::distance(world.character(villager_id).position(), *saved_position) < 0.001F,
          "villager save restores position");

    auto const exercise = [&](auto run) {
        lc1::Character character{world.continent(),
                                 {.position = spawn},
                                 copy_character_init(world.character(villager_id))};
        auto const tick = [&](float seconds, lc1::CharacterIntent const &intent) {
            for (int frame = 0; frame < static_cast<int>(std::round(seconds * 120)); ++frame) {
                apply_character_intent(character, 1.0F / 120, world.continent(), intent);
                record(character);
            }
        };
        run(character, tick);
    };
    lc1::CharacterIntent forward{};
    forward.move = {0, -1};
    forward.face_movement = true;
    auto sprint = forward;
    sprint.sprint = true;
    exercise([&](auto &, auto tick) {
        tick(1.3F, forward);
        tick(1, {});
        tick(2.05F, forward);
        tick(1, {});
        tick(1.6F, forward);
        tick(1.2F, sprint);
        tick(1.2F, forward);
    });
    for (float const turn : {-1.0F, 1.0F}) {
        exercise([&](auto &character, auto tick) {
            lc1::CharacterIntent facing{};
            facing.body_direction = glm::vec3{-turn, 0, 0};
            auto const before = character.position();
            tick(1, facing);
            check(std::abs(character.body_yaw() - turn * 90) < 0.001F &&
                      character.position() == before,
                  "in-place turn changes world yaw while keeping feet near the starting point");
            character.set_body_yaw(0);
            facing.body_direction = glm::vec3{-turn * 0.001F, 0, 1};
            tick(1.6F, facing);
        });
        for (bool const running : {false, true}) {
            exercise([&](auto &, auto tick) {
                tick(running ? 0.85F : 1.45F, running ? sprint : forward);
                auto angled = running ? sprint : forward;
                angled.move = {-turn, -1};
                tick(2, angled);
            });
        }
        exercise([&](auto &, auto tick) {
            tick(turn > 0 ? 0.9F : 1.2F, sprint);
            tick(1.2F, {});
        });
    }
    exercise([&](auto &character, auto tick) {
        lc1::CharacterIntent swing{};
        swing.swing_weapon = true;
        tick(0.2F, swing);
        character.take_damage(1);
        tick(0.5F, forward);
        check(character.timed_animation()->clip == CharacterAnimation::HitReact,
              "hit reaction interrupts slash and locks locomotion through the authored clip");
        character.take_damage(character.max_health());
        tick(3, forward);
        auto const death = *character.timed_animation();
        check(death.clip == CharacterAnimation::Death &&
                  death.seconds ==
                      (*character.animation_motion())[CharacterAnimation::Death].duration,
              "death keeps its last authored frame");
    });
    for (std::size_t index = 0; index < seen.size(); ++index)
        check(seen.test(index), std::format("never selected {}", motion.clips[index].name));
}
} // namespace tests

int main(int argc, char **argv)
{
    if (argc == 3 && !std::string_view{argv[1]}.starts_with("--"))
        return tests::run_case("villager_activity",
                               [&] { tests::villager_activity(argv[1], argv[2]); });
    return tests::run(tests::cases, argc, argv);
}
