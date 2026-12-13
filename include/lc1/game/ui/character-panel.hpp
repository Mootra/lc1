#pragma once

#include "lc1/game/ui/equipment-panel.hpp"
#include "lc1/game/ui/item-list.hpp"

namespace lc1 {
class CharacterPanel {
  public:
    std::optional<CharacterPreviewRequest> draw(GameUiContext const &info, GameUiActions &actions,
                                                bool &open);

  private:
    std::optional<std::uint32_t> selected_party_;
    std::optional<CharacterId> selected_character_;
    ItemList inventory_;
    EquipmentPanel equipment_;
    float preview_yaw_ = -20;
    float preview_zoom_ = 1;
    bool preview_item_ = false;
};

} // namespace lc1
