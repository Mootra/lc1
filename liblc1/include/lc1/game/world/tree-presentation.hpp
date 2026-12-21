#pragma once
#include "lc1/game/world/item-presentation.hpp"
#include "lc1/game/world/tree.hpp"

namespace lc1 {
// Scene owns every placement and outlives this component.
class TreePresentation {
  public:
    TreePresentation(std::filesystem::path const &path, std::span<Tree const> trees,
                     scene::Scene &scene, ModelResources &resources, ItemPresentation const &items);
    void update(std::span<Tree const> trees);

  private:
    struct Animated {
        scene::Model *model;
        std::size_t animation;
        std::size_t pivot;
    };

    struct Instance {
        std::vector<scene::Model *> standing;
        Animated falling;
        Animated stump;
        std::array<Animated, 3> sections;
        std::array<scene::Model *, 3> logs;
    };

    std::map<std::uint32_t, Instance> instances_;
};
} // namespace lc1
