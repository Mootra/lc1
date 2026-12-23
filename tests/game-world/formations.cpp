#include "game-world/fixture.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/world/world-snapshot.hpp"
#include <cmath>

namespace tests {
using namespace lc1;

void formation_layouts()
{
    Formation g{.members = {1, 2, 3, 4, 5, 6, 7, 8}, .x = 3, .z = 5, .spacing = 1.4F};
    auto layout = [&](FormationShape shape) {
        g.shape = shape;
        auto slots = formation_slots(g, .6F);
        check(slots.size() == g.members.size(), "one slot per soldier");
        for (auto const &a : slots)
            for (auto const &b : slots)
                if (&a != &b)
                    check(glm::distance(a.position, b.position) >= .6F,
                          "even dense formations leave room for the collision bodies");
        return slots;
    };
    using enum FormationShape;
    auto line = layout(Line);
    check(line.front().position.y == line.back().position.y, "line presents a single front");
    check(layout(Column).back().position.y > line.back().position.y,
          "column forms behind its front");
    check(layout(Loose).back().position.x > line.back().position.x,
          "loose order increases spacing");
    auto wedge = layout(Wedge);
    check(wedge[0].position.x == g.x && wedge[1].position.x < g.x && wedge[2].position.x > g.x,
          "wedge opens behind a centred point");
    auto wall = layout(ShieldWall);
    check(wall[0].front && !wall.back().front, "shield wall reserves a supporting rank");
    for (auto shape : {Circle, Square})
        for (auto s : layout(shape))
            check(glm::dot(s.position - glm::vec2{g.x, g.z}, s.facing) > 0,
                  "perimeter soldiers face out");
    auto centers = deployment_centers({g, g}, {0, 0}, 0, 0, .6F);
    check(centers.front().x < 0 && centers.back().x > 0,
          "whole-army movement assigns distinct adjacent fronts");
    g.members.push_back(9);
    auto square = layout(Square);
    check(!square.back().front && square.back().position == glm::vec2{g.x, g.z},
          "a filled square protects its centre");
    g.members.pop_back();
    g.passage = 1;
    auto narrow = layout(Line);
    check(narrow.front().position.x == narrow.back().position.x,
          "temporary single file fits a narrow passage");
    g.passage = 0;
    check(layout(Line).back().position == line.back().position,
          "normal frontage returns after clearing the passage");
}

void formation_commands()
{
    TestSaveSlot slot;
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    constexpr PlayerId player{1};
    auto &leader = world.player(player);
    auto *party = leader.party();
    auto const group = [&]() -> Formation const & {
        return world.player(player).party()->formations().at(0);
    };
    for (unsigned id : {100025, 100026, 100027})
        party->recruit(leader, world.character(CharacterId{id}));
    auto send = [&](FormationRequest r) { world.update(0, {{player, {.formation_orders = {r}}}}); };
    using enum FormationAction;
    check(party->formations().empty(), "recruitment alone preserves free follow");
    send({.action = Assign, .number = 1, .members = {100025, 100026, 100027, 1, 100024}});
    check(group().members.size() == 3, "only owned AI members can form ranks");
    send({.action = Assign, .number = 2, .members = {100027}});
    check(group().members.size() == 2 && party->formations().size() == 2,
          "transferring a soldier cannot duplicate it");
    send({.action = Shape, .number = 1, .shape = FormationShape::Line});
    send({.action = Commander, .number = 1, .target = 100025});
    send({.action = Order,
          .number = 1,
          .order = FormationOrder::Move,
          .point = {0, 55},
          .yaw = 90,
          .columns = 2});
    check(group().order == FormationOrder::Move &&
              party->formations()[1].order == FormationOrder::Follow,
          "orders are scoped to a group");
    auto snapshot = capture_world(world);
    send({.action = Kneel, .number = 1});
    check(!snapshot.party(party->keyid()).formations()[0].kneel,
          "a published formation is independent");
    Save::write(slot.directory(), world.snapshot());
    world.load(Save{slot.directory()});
    check(group().kneel && group().commander == 100025 && group().shape == FormationShape::Line &&
              group().yaw == 90 && group().z == 55,
          "orders, commander and formation survive save/load");
    send({.action = Order, .order = FormationOrder::Move, .point = {0, 45}, .yaw = 0});
    check(group().x < 0 && world.player(player).party()->formations().back().x > 0,
          "all groups get their own sector at a shared destination");
    send({.action = Order, .number = 1, .order = FormationOrder::Follow});
    auto &captain = world.player(player);
    auto const yaw = group().yaw;
    captain.set_body_yaw(60);
    world.update(.02F, {});
    check(group().yaw == yaw, "turning in place leaves march orientation unchanged");
    captain.move(world.continent(), {1, 0, 0});
    world.update(.02F, {});
    check(std::abs(group().yaw + 90) < .1F, "march facing follows actual leader movement");
    world.character(CharacterId{100025}).take_damage(500);
    world.update(.02F, {});
    check(group().commander == 0 && group().members.size() == 1 && group().routing,
          "loss of commander and half the formation breaks morale");
    send({.action = Disband});
    check(captain.party()->formations().empty() &&
              world.character(CharacterId{100026}).companion_order() == CompanionOrder::Follow,
          "disband returns survivors to free follow");
}

void formation_passage()
{
    TestSaveSlot slot;
    auto data = Save{slot.directory()}.data();
    for (auto &record : data.characters) {
        if (record.keyid == 1) {
            record.x = 15;
            record.z = 49;
        }
        if (record.keyid >= 100025 && record.keyid <= 100028) {
            record.x = 20;
            record.z = 46 + 1.5F * float(record.keyid - 100025);
            record.base_walk_speed = 2.9F;
            record.main_hand = 1001;
        }
    }
    Save::write(slot.directory(), data);
    std::array blocks{ContinentBlock{{17, 0, 20}, {19.25F, 3, 23}},
                      ContinentBlock{{20.75F, 0, 20}, {23, 3, 23}},
                      ContinentBlock{{17.65F, 0, 27.65F}, {18.35F, 3, 28.35F}}};
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures, blocks};
    constexpr PlayerId player{1};
    auto &leader = world.player(player);
    auto *party = leader.party();
    for (unsigned id = 100025; id <= 100028; ++id)
        party->recruit(leader, world.character(CharacterId{id}));
    using enum FormationAction;
    world.update(
        0, {{player,
             {.formation_orders = {
                  {.action = Assign, .number = 1, .members = {100025, 100026, 100027, 100028}},
                  {.action = Shape, .number = 1, .shape = FormationShape::Line},
                  {.action = Order,
                   .number = 1,
                   .order = FormationOrder::Move,
                   .point = {20, 61},
                   .yaw = 180}}}}});
    auto const &group = party->formations().front();
    bool narrowed = false;
    for (int tick = 0; tick < 300; ++tick) {
        world.update(1.F / 60, {});
        narrowed |= group.passage == 1;
        for (auto id : group.members) {
            auto p = world.character(CharacterId{id}).position();
            if (p.z >= 52 && p.z <= 55)
                check(std::abs(p.x - 20) < .75F,
                      "the rank passes through the gate instead of passing outside its walls");
        }
    }
    check(narrowed && group.passage == 0 && group.shape == FormationShape::Line &&
              group.order == FormationOrder::Hold,
          "a single obstacle on one flank does not prevent reforming after the gate");
    for (auto id : group.members)
        check(std::abs(world.character(CharacterId{id}).position().z - 61) < .5F,
              "the rear rank reaches the same deployment line");
}

void formation_march()
{
    TestSaveSlot slot;
    auto data = Save{slot.directory()}.data();
    data.equipments.push_back({9, EquipmentType::Shield, 0});
    data.weapons.push_back({.keyid = 1010, .attack = 9, .range = 2.45F, .model = {}});
    for (auto &c : data.characters) {
        if (c.keyid == 1) {
            c.x = 0;
            c.z = 48;
        }
        if (c.keyid == 100025) {
            c.x = .55F;
            c.z = 51;
            c.main_hand = 1010;
        }
        if (c.keyid == 100026) {
            c.x = -.55F;
            c.main_hand = 1001;
            c.z = 51;
            c.equipment[EquipmentType::Shield] = 9;
        }
    }
    Save::write(slot.directory(), data);
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    constexpr PlayerId player{1};
    auto &leader = world.player(player);
    auto &shield = world.character(CharacterId{100026});
    auto &spear = world.character(CharacterId{100025});
    auto *party = leader.party();
    party->recruit(leader, spear);
    party->recruit(leader, shield);
    using enum FormationAction;
    auto send = [&](FormationRequest request) {
        world.update(0, {{player, {.formation_orders = {request}}}});
    };
    auto advance = [&](int frames) {
        for (int i = 0; i < frames; ++i)
            world.update(1.F / 60, {});
    };
    send({.action = Assign, .number = 1, .members = {100025, 100026}});
    send({.action = Shape, .number = 1, .shape = FormationShape::ShieldWall});
    send({.action = Kneel, .number = 1});
    send({.action = Order, .number = 1, .order = FormationOrder::Move, .point = {0, 54}, .yaw = 0});
    advance(160);
    auto const &unit = party->formations().front();
    check(unit.order == FormationOrder::Hold && unit.members.front() == shield.id().value &&
              shield.position().z < spear.position().z && shield.crouch_amount() > .9F &&
              spear.crouch_amount() == 0,
          "a deployed shield wall halts, kneels and screens its spear rank");
    send({.action = Order, .number = 1, .order = FormationOrder::Drill});
    advance(90);
    check(unit.training > 0, "stationary drill increases formation training");
    send({.action = Order, .number = 1, .order = FormationOrder::Regroup});
    advance(200);
    check(unit.order == FormationOrder::Hold && shield.position().z < 51 && spear.position().z < 52,
          "regroup returns to the leader and halts");
    party->command(leader, shield, CompanionOrder::Wait);
    check(!std::ranges::contains(unit.members, shield.id().value) &&
              shield.companion_order() == CompanionOrder::Wait,
          "individual wait releases the soldier from the formation");
}

void bow_flight()
{
    TestSaveSlot slot{1004};
    auto data = Save{slot.directory()}.data();
    for (auto &c : data.characters) {
        if (c.keyid == 1)
            c.bag = {{12, 2}};
        if (c.keyid == 100025)
            c.z = 56;
    }
    Save::write(slot.directory(), data);
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    auto &player = world.player(PlayerId{1});
    auto &target = world.character(CharacterId{100025});
    target.set_controller(nullptr);
    PlayerControls const start{
        .view = {.mouse_enabled = true}, .swing_weapon = true, .hold_attack = true};
    PlayerControls const release{.view = {.mouse_enabled = true}, .release_attack = true};
    auto input = [&](float dt, PlayerControls controls) {
        world.update(dt, {{PlayerId{1}, controls}});
    };
    input(.25F, start);
    check(player.bow_draw() == .25F && player.bag().quantity_of(12) == 2,
          "drawing reserves no ammunition");
    input(.01F, {});
    check(!player.bow_draw() && world.arrows().empty() && player.bag().quantity_of(12) == 2,
          "interrupting draw cancels without firing");
    input(.25F, start);
    input(.01F, release);
    check(world.arrows().size() == 1 && player.bag().quantity_of(12) == 1,
          "a short draw releases one arrow");
    auto const weak = world.arrows().front();
    auto const before = capture_world(world);
    input(.1F, release);
    check(world.arrows().size() == 1 && world.arrows()[0].position.y < weak.position.y &&
              world.arrows()[0].velocity.y < 0 && target.health() == target.max_health(),
          "gravity acts during flight, repeated release cannot shoot again");
    auto const midway = interpolate_world(before, capture_world(world), .5F);
    check(midway.arrows.size() == 1 && midway.arrows.front().position.z < weak.position.z &&
              midway.arrows.front().position.z > world.arrows().front().position.z,
          "snapshots interpolate flying arrows");
    world.update(2.F, {});
    check(world.arrows().empty(), "a projectile expires at impact or range");
    auto const health = target.health();
    input(1.2F, start);
    check(player.bow_draw() == 1.F && world.arrows().empty(),
          "holding at full draw waits for release");
    input(.01F, release);
    check(world.arrows().size() == 1 && world.arrows()[0].damage > weak.damage &&
              glm::length(world.arrows()[0].velocity) > glm::length(weak.velocity) &&
              player.bag().quantity_of(12) == 0,
          "full draw raises speed and damage");
    world.update(.3F, {});
    check(world.arrows().empty() && target.health() < health,
          "a flying arrow damages its target on impact");
    input(2.F, start);
    input(.01F, release);
    check(!player.bow_draw() && world.arrows().empty(), "no arrow can be fired from an empty bag");
}

void formation_fire()
{
    TestSaveSlot slot;
    auto data = Save{slot.directory()}.data();
    std::ranges::find(data.parties, 3U, &SerializedParty::keyid)->faction = 2;
    data.equipments.push_back({9, EquipmentType::Shield, 0});
    for (auto &c : data.characters) {
        if (c.keyid == 100025) {
            c.combat_behavior = CombatBehavior::Aggressive;
            c.main_hand = 1004;
            c.bag = {{12, 4}};
            c.x = 0;
            c.z = 48;
        }
        if (c.keyid == 100024) {
            c.equipment[EquipmentType::Shield] = 9;
            c.x = 0;
            c.z = 40;
            c.body_yaw = 180;
        }
        if (c.keyid == 1) {
            c.x = 0;
            c.z = 44;
        }
    }
    Save::write(slot.directory(), data);
    GameWorld world{Save{slot.directory()}, dialog_catalog, fixtures};
    constexpr PlayerId player{1};
    auto &leader = world.player(player);
    auto &target = world.character(CharacterId{100024});
    auto &archer = world.character(CharacterId{100025});
    target.set_controller(nullptr);
    leader.party()->recruit(leader, archer);
    leader.party()->command(leader, archer, CompanionOrder::Follow);
    leader.move(world.continent(), {2, 0, 0});
    world.update(.1F, {{player, {.social = SocialRequest{SocialAction::War, 2}}}});
    check(archer.bow_draw().has_value(),
          "a following archer draws against a visible wartime enemy");
    leader.move(world.continent(), {-2, 0, 0});
    world.update(.01F,
                 {{player,
                   {.formation_orders = {
                        {.action = FormationAction::Assign, .number = 1, .members = {100025}}}}}});
    check(target.health() == target.max_health() &&
              leader.party()->formations().front().volley == 0,
          "a friendly body in the lane prevents shooting");
    check(!archer.bow_draw() && archer.bag().quantity_of(12) == 4,
          "a blocked archer saves ammunition");
    leader.move(world.continent(), {2, 0, 0});
    for (int i = 0; i < 15 && world.arrows().empty(); ++i)
        world.update(.1F, {});
    check(world.arrows().size() == 1 && archer.bag().quantity_of(12) == 3 &&
              target.health() == target.max_health(),
          "a volley consumes an arrow before impact");
    world.update(.35F, {});
    check(world.arrows().empty(), "the first arrow has reached the shield");
    check(target.health() == target.max_health() && leader.party()->formations().front().volley > 0,
          "a raised shield intercepts a frontal volley");
    world.update(0, {{player,
                      {.formation_orders = {
                           {.action = FormationAction::Fire, .number = 1, .enabled = false}}}}});
    target.set_body_yaw(0);
    world.update(2.1F, {});
    check(target.health() == target.max_health(), "hold fire outlasts the firing cooldown");
    world.update(0, {{player,
                      {.formation_orders = {
                           {.action = FormationAction::Fire, .number = 1, .enabled = true}}}}});
    for (int i = 0; i < 21; ++i)
        world.update(.1F, {});
    check(target.health() < target.max_health(), "an exposed enemy can be hit after reloading");
}
} // namespace tests
