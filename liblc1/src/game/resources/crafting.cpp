#include "lc1/game/resources/crafting.hpp"
#include "lc1/game/resources/catalog.hpp"

namespace lc1::game {

Recipe const &iron_helmet_recipe()
{
    static Recipe const recipe{{{&iron, 1}, {&wood, 1}, {&moneta, 5}}, {{&iron_helmet, 1}}};
    return recipe;
}

Recipe const *find_recipe(std::string_view id)
{
    static Recipe const processing{{{&pig_iron, 2}, {&moneta, 1}}, {{&iron, 1}}};
    if (id == "process_iron")
        return &processing;
    return id == "iron_helmet" ? &iron_helmet_recipe() : nullptr;
}

} // namespace lc1::game
