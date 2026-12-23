#pragma once

#include "lc1/game/terrain/terrain.hpp"
#include <algorithm>
#include <cmath>

namespace lc1::density {
constexpr float band = 2 * Terrain::spacing;

inline std::int16_t quantize(float distance)
{
    return static_cast<std::int16_t>(std::round(std::clamp(distance / band, -1.F, 1.F) * 32767.F));
}

} // namespace lc1::density
