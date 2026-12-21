#include "lc1/game/character/bag.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/resources/crafting.hpp"
#include "support/check.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace tests {
using namespace lc1::game;

void catalog_identity()
{
    std::vector<std::uint32_t> keys;
    for (auto const *resource : resources) {
        keys.push_back(resource->keyid);
        check(find_resource(resource->keyid) == resource, "lookup returns the catalog definition");
    }
    std::ranges::sort(keys);
    check(std::ranges::adjacent_find(keys) == keys.end() && !find_resource(9001),
          "catalog keyids stay unique so a lookup cannot hide a definition");
}

void bag_weight()
{
    ResourceDefinition const lumber{1, "Lumber", ResourceCategory::Material, 1000};
    ResourceDefinition const ore{2, "Ore", ResourceCategory::Material, 2000};
    ResourceDefinition const coin{3, "Coin", ResourceCategory::Currency, 10};
    Bag bag{3000};
    check(bag.add(lumber, 1) && bag.add(ore, 1) && bag.total_weight() == 3000 &&
              bag.max_weight() == 3000 && !bag.add(coin, 1),
          "mixed resources use unit weights and reject excess weight without mutation");
    check(bag.remove(ore, 1) && bag.total_weight() == 1000 && bag.add(coin, 200) &&
              bag.total_weight() == 3000,
          "removing weighted resources releases exactly their weight");
    check(!bag.add(lumber, std::numeric_limits<std::uint32_t>::max()) &&
              bag.total_weight() == 3000 && bag.quantity_of(lumber.keyid) == 1,
          "weight multiplication cannot wrap before the capacity check");
}

void bag_exchange()
{
    ResourceDefinition const light{9001, "Light", ResourceCategory::Equipment, 500};
    ResourceDefinition const heavy{9002, "Heavy", ResourceCategory::Equipment, 1500};
    ResourceDefinition const token{9003, "Token", ResourceCategory::Material, 0};
    Bag bag{1500};
    check(!bag.can_exchange(&light, &heavy) && !bag.exchange(&light, &heavy),
          "a missing item cannot be traded out of the bag");
    check(bag.add(light, 1) && bag.can_exchange(&light, &heavy) &&
              bag.quantity_of(light.keyid) == 1 && bag.total_weight() == 500 &&
              bag.exchange(&light, &heavy) && bag.total_weight() == 1500 &&
              bag.quantity_of(heavy.keyid) == 1 && bag.quantity_of(light.keyid) == 0,
          "preview preserves the bag and its freed space counts toward an exact-fit exchange");
    auto const max_count = std::numeric_limits<std::uint32_t>::max();
    check(bag.add(token, max_count) && !bag.can_exchange(&heavy, &token) &&
              !bag.exchange(&heavy, &token) && bag.quantity_of(heavy.keyid) == 1 &&
              bag.exchange(&token, &token) && bag.quantity_of(token.keyid) == max_count,
          "a full stack rejects another item but can exchange one of its own");
}

void crafting_capacity()
{
    auto const &recipe = iron_helmet_recipe();
    auto const capacity = iron.weight + wood.weight + 5 * moneta.weight;
    Bag limited{capacity};
    check(limited.add(moneta, 5) && limited.add(wood, 1) && limited.add(iron, 1),
          "prepare a bag exactly at its weight limit");
    check(recipe.input_weight == capacity && recipe.output_weight == iron_helmet.weight,
          "helmet recipe reports the weight of its inputs and outputs");
    Recipe too_large{recipe.inputs, {{&wood, 1}, {&iron, 18}}};
    check(!craft(limited, too_large) && limited.quantity_of(moneta.keyid) == 5 &&
              limited.quantity_of(wood.keyid) == 1 && limited.quantity_of(iron.keyid) == 1 &&
              limited.total_weight() == capacity,
          "failure on a later output preserves all materials and weight");
    check(can_craft(limited, recipe) && limited.quantity_of(moneta.keyid) == 5 &&
              limited.total_weight() == capacity,
          "a full bag can craft when consuming the ingredients frees enough weight");
}

void crafting_overflow()
{
    ResourceDefinition const heavy{9001, "Heavy", ResourceCategory::Equipment, 2500};
    Bag overflow{std::numeric_limits<std::uint32_t>::max()};
    auto const limit = overflow.max_weight() / heavy.weight;
    check(overflow.add(heavy, limit) && !overflow.add(heavy, 1),
          "capacity checks cannot wrap around the weight counter");
    Recipe overflowing_output{{}, {{&heavy, 1}}};
    check(!craft(overflow, overflowing_output) && overflow.quantity_of(heavy.keyid) == limit,
          "output overflow preserves the existing inventory");
}

void recipe_identity()
{
    ResourceDefinition const crystal{9001, "Crystal", ResourceCategory::Material, 125};
    ResourceDefinition const coin{9002, "Coin", ResourceCategory::Currency, 10};
    Bag bag{500};
    check(bag.add(crystal, 4) && bag.quantity_of(crystal.keyid) == 4 && bag.total_weight() == 500 &&
              !bag.add(crystal, 1),
          "new resource records work without an enum or subclass");
    Recipe recipe{{{&crystal, 4}}, {{&coin, 10}}};
    check(craft(bag, recipe) && bag.quantity_of(crystal.keyid) == 0 &&
              bag.quantity_of(coin.keyid) == 10 && bag.total_weight() == 100 &&
              bag.max_weight() == 500,
          "recipes consume and produce resources by their record identities");
}

void repeated_inputs()
{
    Bag bag{10000};
    check(bag.add(wood, 1), "prepare repeated recipe inputs");
    Recipe repeated{{{&wood, 2}, {&wood, 1}}, {{&iron_helmet, 1}}};
    check(!craft(bag, repeated) && bag.quantity_of(wood.keyid) == 1,
          "insufficient materials leave inventory unchanged");
    check(bag.add(wood, 1) && !craft(bag, repeated) && bag.quantity_of(wood.keyid) == 2 &&
              bag.quantity_of(iron_helmet.keyid) == 0,
          "repeated inputs cannot consume the same resources twice");
}

void iron_processing()
{
    Bag bag{2 * pig_iron.weight + moneta.weight};
    check(bag.add(pig_iron, 2) && bag.add(moneta, 1), "prepare a full bag for processing");
    auto const *recipe = find_recipe("process_iron");
    check(recipe && craft(bag, *recipe) && bag.quantity_of(iron.keyid) == 1 &&
              bag.quantity_of(pig_iron.keyid) == 0 && bag.quantity_of(moneta.keyid) == 0,
          "processing atomically exchanges two pig iron and the fee for iron in a full bag");
    check(!craft(bag, *recipe) && bag.quantity_of(iron.keyid) == 1,
          "missing inputs leave processed iron intact");
}
} // namespace tests
