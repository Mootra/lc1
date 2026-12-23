#pragma once

#include "lc1/game/character/character-id.hpp"
#include "lc1/game/resources/resource.hpp"

namespace lc1 {

struct DropRequest {
    CharacterId character;
    game::ResourceStack stack;
};

} // namespace lc1
