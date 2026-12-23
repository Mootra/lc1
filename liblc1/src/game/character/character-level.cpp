#include "lc1/game/character/character-level.hpp"

#include "lc1/error.hpp"
#include <cmath>

namespace lc1 {

CharacterLevel::CharacterLevel(int value) : value_(value)
{
    if (value < 1)
        throw Error("invalid character level {}: minimum is 1", value);
}

float CharacterLevel::pace_multiplier() const
{
    float const extra = agility() - 0.1F;
    return 1.0F + 0.1F * (std::sqrt(1.0F + extra) - 1.0F);
}

} // namespace lc1
