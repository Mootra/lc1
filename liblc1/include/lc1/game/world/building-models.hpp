#pragma once

#include "lc1/scene/model.hpp"
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>

namespace lc1 {
class Continent;
class ModelResources;

// Placements borrow shared assets from ModelResources for the whole session.
// IDs match the foundations used for collision, support and saved ruins.
struct BuildingModels {
    std::map<std::uint32_t, scene::Model> buildings;
    std::optional<scene::Model> wheel;

    static BuildingModels load(std::filesystem::path const &path, Continent const &continent,
                               ModelResources &resources);
};
} // namespace lc1
