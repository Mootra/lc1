#pragma once

#include "lc1/game/ui/game-ui-context.hpp"
struct ImVec2;

namespace lc1 {
class EquipmentPanel {
  public:
    void select(game::ResourceDefinition const &resource, WorldDefinitions const &definitions);
    void draw(CharacterSnapshot const &person, ImVec2 size,
              game::ResourceDefinition const *resource, GameUiContext const &info,
              GameUiActions &actions);

  private:
    int slot_ = -1;
    float position_ = 0;
    float target_ = 0;
};

} // namespace lc1
