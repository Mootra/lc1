#pragma once

#include "lc1/game/ui/character-panel.hpp"
#include "lc1/game/ui/game-ui-context.hpp"
#include "lc1/vk/render/text-pass.hpp"
#include "lc1/vk/resources/gpu-font.hpp"
#include <array>
#include <filesystem>

namespace lc1 {
struct GameLocation;

class GameUi {
  public:
    explicit GameUi(std::filesystem::path settings_file);

    GameUiActions update(GameUiContext const &context);

    bool gameplay_enabled() const;

    bool settings_open() const { return state_ == State::InSettings; }

    std::optional<CharacterPreviewRequest> character_preview() const;

    void open_save(std::string_view name);

    void open_load();

    void saved();

    void start_game();

    void toggle_player_info();

    // Esc: opens the debug panel and menu over the running game, and closes them again.
    // While they are open gameplay input stops and the cursor is released in every view
    // mode, because gameplay_enabled() is false.
    void toggle_menu();

    void set_save_status(std::string status);

    std::vector<ScreenTextItem> screen_labels(WorldSnapshot const &world, PlayerId observer,
                                              GpuFont const &font, FrameExtent extent,
                                              GameLocation location) const;

  private:
    void debug_panel(GameUiContext const &info, GameUiActions &actions);
    void persist_ui_scale() const;

    enum class State { MainMenu, InSettings, InGame };
    std::filesystem::path settings_file_;
    State state_ = State::MainMenu;
    float ui_scale_ = 1.3F;
    float volume_ = 50.0F;
    std::string save_status_ = "F6: Save game | F9: Load game";
    std::array<char, 129> save_name_{};
    bool save_open_ = false;
    bool load_open_ = false;
    bool player_info_opened_ = false;

    CharacterPanel character_panel_;
    std::optional<CharacterPreviewRequest> character_preview_;
};

} // namespace lc1
