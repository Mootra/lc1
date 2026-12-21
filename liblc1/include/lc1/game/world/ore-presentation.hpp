#pragma once
#include "lc1/game/world/item-presentation.hpp"
#include "lc1/game/world/ore-node.hpp"

namespace lc1 {
// Scene owns the vein and its drop placements and outlives this component.
class OrePresentation {
  public:
    OrePresentation(std::span<OreNode const> nodes, scene::Scene &scene,
                    ItemPresentation const &items);
    void update(std::span<OreNode const> nodes);

  private:
    struct Instance {
        scene::Model *vein;
        std::array<scene::Model *, 3> drops;
    };

    std::map<std::uint32_t, Instance> instances_;
    glm::vec3 extent_;
};
} // namespace lc1
