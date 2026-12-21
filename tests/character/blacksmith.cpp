#include "character/fixture.hpp"
#include "lc1/game/character/character.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/resources/crafting.hpp"
#include "support/dialog-choice.hpp"
#include "support/fixtures.hpp"

#include <algorithm>

namespace tests {
void blacksmith_forging()
{
    using namespace lc1::game;
    auto continent = make_world();
    lc1::Character player{
        continent, {.position = continent.spawn()}, {.keyid = 101, .name = "Customer"}};
    lc1::Character smith{
        continent, {.position = continent.spawn()}, {.keyid = 9004, .name = "Blacksmith"}};
    auto &bag = player.bag();
    auto const capacity = iron.weight + wood.weight + 5 * moneta.weight;
    bag = Bag{capacity};
    check(bag.add(moneta, 5) && bag.add(wood, 1) && bag.add(iron, 1),
          "prepare exact crafting inputs through the public bag interface");
    lc1::DialogCatalog const catalog{dialog_catalog};
    auto const &script =
        catalog.script(catalog.select(player, smith, lc1::DialogTrigger::Interaction));
    auto const open_offer = [&](lc1::Dialog &dialog) {
        check(dialog.start(player, smith), "open the blacksmith dialog");
        dialog.respond(player, response_index(dialog, "ask"));
        auto const seconds = catalog.settings().line_seconds;
        dialog.update(seconds, false, seconds);
        auto const forge = response_index(dialog, "forge");
        check(dialog.response_available(forge), "exact ingredients allow forging");
        return forge;
    };

    lc1::Dialog dialog{script};
    auto const stale = open_offer(dialog);
    check(bag.remove(moneta, 1), "remove one coin before choosing the stale response");
    dialog.respond(player, stale);
    check(!dialog.displaying_response() && bag.quantity_of(iron.keyid) == 1 &&
              bag.quantity_of(wood.keyid) == 1 && bag.quantity_of(moneta.keyid) == 4 &&
              bag.quantity_of(iron_helmet.keyid) == 0,
          "stale unaffordable choice consumes nothing");
    check(dialog.candidate_responses().size() == 1 && dialog.response_id(0) == "cancel",
          "unaffordable crafting still allows exiting");

    check(bag.add(moneta, 1), "restore the missing coin");
    dialog.clear();
    auto const forge = open_offer(dialog);
    dialog.respond(player, forge);
    dialog.respond(player, forge);
    check(bag.quantity_of(iron_helmet.keyid) == 1 && bag.quantity_of(moneta.keyid) == 0 &&
              bag.quantity_of(wood.keyid) == 0 && bag.quantity_of(iron.keyid) == 0,
          "forging consumes exactly one recipe and repeated input cannot duplicate the result");
    check(!craft(bag, iron_helmet_recipe()), "missing materials cannot forge a second helmet");

    auto target_script = script;
    for (auto &node : target_script.nodes)
        for (auto &choice : node.choices)
            if (choice.id == "forge")
                choice.customer = lc1::DialogRole::Target;
    target_script.validate();
    auto &smith_bag = smith.bag();
    check(smith_bag.add(moneta, 5) && smith_bag.add(wood, 1) && smith_bag.add(iron, 1),
          "prepare ingredients for the target customer");
    lc1::Dialog target_dialog{target_script};
    auto const target_forge = open_offer(target_dialog);
    target_dialog.respond(player, target_forge);
    check(smith_bag.quantity_of(iron_helmet.keyid) == 1 &&
              smith_bag.quantity_of(moneta.keyid) == 0 && smith_bag.quantity_of(iron.keyid) == 0 &&
              smith_bag.quantity_of(wood.keyid) == 0 && bag.quantity_of(iron_helmet.keyid) == 1,
          "Craft uses customer independently of the respondent and recruiter");

    check(bag.remove(iron_helmet, 1) && bag.add(wood, capacity / wood.weight) && !bag.add(wood, 1),
          "crafting commits the weight counter together with the stacks");
}

void unavailable_processing()
{
    auto continent = make_world();
    lc1::Character customer{continent, {}, {.keyid = 9005, .name = "Test customer"}};
    lc1::Character smith{continent, {}, {.keyid = 9004, .name = "Test smith"}};
    auto script = lc1::DialogScript::load(fixtures / "dialogs/blacksmith.yaml");
    script.entry = "process_offer";
    lc1::Dialog automated{script};
    check(automated.start(customer, smith), "start unavailable processing dialogue");
    automated.update(1.5F, true, 1.5F);
    automated.update(1.5F, true, 1.5F);
    check(automated.current_node_id() == "greeting",
          "automatic response skips disabled high-priority processing");
}
} // namespace tests
