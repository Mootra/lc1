#pragma once

#include "lc1/game/continent/continent.hpp"
#include "support/check.hpp"
#include <cmath>
#include <string_view>
#include <vector>

namespace tests {
inline bool near(float a, float b)
{
    return std::abs(a - b) < 0.001F;
}

inline bool near(glm::vec3 a, glm::vec3 b)
{
    return glm::length(a - b) < 0.001F;
}

template <typename Function> void rejects(Function function, std::string_view message)
{
    bool rejected = false;
    try {
        function();
    }
    catch (lc1::Error const &) {
        rejected = true;
    }
    check(rejected, message);
}

inline lc1::ContinentData make_world_data()
{
    return {
        .origin = {-16.0F, -16.0F},
        .tile_size = 16.0F,
        .tiles = std::vector(2, std::vector<lc1::TileData>(2)),
        .spawn = {1.0F, 0.0F, 2.0F},
        .patches = {},
        .blocks = {{{5, 0, -10}, {5.1F, 4, 10}}},
        .regions = {{lc1::RegionId{1}, "Plain", lc1::RegionType::Plain}},
        .locations = {},
        .roads = {},
        .height_samples = {},
    };
}

inline lc1::Continent make_world()
{
    return lc1::Continent{make_world_data()};
}
} // namespace tests
