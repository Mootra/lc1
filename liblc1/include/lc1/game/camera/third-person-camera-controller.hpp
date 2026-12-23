#pragma once
#include "lc1/game/world/ore-node.hpp"

#include "lc1/game/world/tree.hpp"
#include <glm/glm.hpp>
#include <span>

namespace lc1 {

namespace scene {
class FpsCamera;
} // namespace scene

class Continent;
class Terrain;
struct CharacterPose;

class ThirdPersonCameraController {
  public:
    void set_angles(glm::vec2 angles);
    void orbit(glm::vec2 look_delta);
    glm::vec3 heading() const;
    void update(scene::FpsCamera &camera, CharacterPose const &player, Continent const &continent,
                std::span<Tree const> trees = {}, std::span<OreNode const> ores = {},
                Terrain const *terrain = nullptr) const;

  private:
    glm::vec2 angles_{};
};

} // namespace lc1
