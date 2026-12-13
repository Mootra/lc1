#include "lc1/game/ui/game-ui.hpp"

#include "lc1/game/ui/music-browser.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <fstream>
#include <imgui.h>
#include <ranges>
#include <rfl/yaml.hpp>
#include <spdlog/spdlog.h>
#include <utility>

namespace lc1 {
namespace {
constexpr float default_ui_scale = 1.3F;
constexpr float minimum_ui_scale = 1.0F;
constexpr float maximum_ui_scale = 2.0F;

struct UiSettingsFile {
    float ui_scale;
};

} // namespace

GameUi::GameUi(std::filesystem::path settings_file) : settings_file_(std::move(settings_file))
{
    if (settings_file_.empty())
        return;

    auto stream = std::ifstream{settings_file_};
    if (!stream) {
        persist_ui_scale();
        return;
    }

    auto settings = rfl::yaml::read<UiSettingsFile, rfl::NoOptionals>(stream);
    if (!settings) {
        spdlog::warn("[ui] cannot read {}: {}", settings_file_.string(), settings.error().what());
        return;
    }
    if (!std::isfinite(settings->ui_scale)) {
        spdlog::warn("[ui] ignoring non-finite scale in {}", settings_file_.string());
        return;
    }
    ui_scale_ = std::clamp(settings->ui_scale, minimum_ui_scale, maximum_ui_scale);
}

void GameUi::persist_ui_scale() const
{
    if (settings_file_.empty())
        return;

    std::error_code error;
    auto const parent = settings_file_.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, error);
    if (error) {
        spdlog::warn("[ui] cannot create {}: {}", parent.string(), error.message());
        return;
    }

    auto stream = std::ofstream{settings_file_, std::ios::binary | std::ios::trunc};
    if (!stream) {
        spdlog::warn("[ui] cannot write {}", settings_file_.string());
        return;
    }
    rfl::yaml::write(UiSettingsFile{.ui_scale = ui_scale_}, stream);
    if (!stream)
        spdlog::warn("[ui] failed while writing {}", settings_file_.string());
}

void GameUi::open_save(std::string_view name)
{
    save_name_.fill('\0');
    std::ranges::copy(name.substr(0, save_name_.size() - 1), save_name_.begin());
    save_open_ = true;
    load_open_ = false;
}

void GameUi::toggle_menu()
{
    // One key both opens and closes the overlay; opening it never quits.
    if (state_ == State::InGame) {
        save_open_ = false;
        load_open_ = false;
        player_info_opened_ = false;
        state_ = State::MainMenu;
    }
    else {
        state_ = State::InGame;
    }
}

GameUiActions GameUi::update(GameUiContext const &info)
{
    character_preview_.reset();
    GameUiActions actions;

    // Rebuild from the unscaled defaults so changing the slider never accumulates rounding error.
    ImGuiStyle scaled_style{};
    std::ranges::copy(ImGui::GetStyle().Colors, scaled_style.Colors);
    scaled_style.ScaleAllSizes(ui_scale_);
    scaled_style.FontScaleMain = ui_scale_;
    ImGui::GetStyle() = scaled_style;

    // The debug page belongs to the overlay: during play the screen shows the game, and
    // Esc brings both the page and the menu back together.
    if (state_ != State::InGame)
        debug_panel(info, actions);
    info.music.update();

    constexpr ImGuiWindowFlags menu_flags =
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize;
    switch (state_) {
    case State::MainMenu:
        ImGui::Begin("lc1 main menu##menu", nullptr, menu_flags);
        if (ImGui::Button("Start Game"))
            actions.start = true; // TODO
        if (ImGui::Button("Load Game")) {
            open_load();
            actions.refresh_saves = true;
        }
        if (ImGui::Button("Settings"))
            state_ = State::InSettings;
        if (ImGui::Button("Quit"))
            actions.quit = true;
        ImGui::End();
        break;
    case State::InSettings: {
        ImGui::Begin("lc1 settings##menu", nullptr, menu_flags);
        if (ImGui::SliderFloat("Volume", &volume_, 0, 100))
            actions.volume = volume_;
        float ui_scale_percent = ui_scale_ * 100.0F;
        ImGui::SetNextItemWidth(180.0F * ui_scale_);
        if (ImGui::SliderFloat("UI scale", &ui_scale_percent, 100.0F, 200.0F, "%.0f%%",
                               ImGuiSliderFlags_AlwaysClamp))
            ui_scale_ = std::clamp(ui_scale_percent / 100.0F, minimum_ui_scale, maximum_ui_scale);
        if (ImGui::IsItemDeactivatedAfterEdit())
            persist_ui_scale();
        if (ImGui::Button("Reset scale")) {
            ui_scale_ = default_ui_scale;
            persist_ui_scale();
        }
        if (ImGui::Button("Back to Main Menu"))
            state_ = State::MainMenu;
        ImGui::End();
        break;
    }
    case State::InGame:
        break;
    }
    if (save_open_) {
        ImGui::Begin("Save game##save", &save_open_, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::InputText("Save name", save_name_.data(), save_name_.size());
        auto const name = std::string_view{save_name_.data()};
        bool const overwrite = std::ranges::find(info.saves, name) != info.saves.end();
        if (overwrite)
            ImGui::TextUnformatted("Saving will overwrite this slot.");
        ImGui::BeginDisabled(name.empty());
        if (ImGui::Button(overwrite ? "Overwrite save" : "Save"))
            actions.save = std::string{name};
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            save_open_ = false;
        ImGui::TextUnformatted(save_status_.c_str());
        ImGui::End();
    }
    if (load_open_) {
        ImGui::Begin("Load game##load", &load_open_, ImGuiWindowFlags_AlwaysAutoResize);
        if (ImGui::Button("Refresh"))
            actions.refresh_saves = true;
        if (info.saves.empty())
            ImGui::TextUnformatted("No saves found.");
        for (auto const &name : info.saves) {
            ImGui::PushID(name.c_str());
            ImGui::TextUnformatted(name.c_str());
            ImGui::SameLine();
            if (ImGui::Button("Load"))
                actions.load = name;
            ImGui::PopID();
        }
        ImGui::TextUnformatted("Loading replaces the current unsaved game.");
        ImGui::TextUnformatted(save_status_.c_str());
        if (ImGui::Button("Cancel"))
            load_open_ = false;
        ImGui::End();
    }

    if (player_info_opened_ && !save_open_ && !load_open_)
        character_preview_ = character_panel_.draw(info, actions, player_info_opened_);

    return actions;
}

void GameUi::toggle_player_info()
{
    // A gameplay panel: the pause overlay closes it, and B opens it again in game.
    if (state_ == State::InGame && !save_open_ && !load_open_)
        player_info_opened_ = !player_info_opened_;
}

std::optional<CharacterPreviewRequest> GameUi::character_preview() const
{
    return character_preview_;
}

bool GameUi::gameplay_enabled() const
{
    return state_ == State::InGame && !save_open_ && !load_open_ && !player_info_opened_;
}

void GameUi::open_load()
{
    load_open_ = true;
    save_open_ = false;
}

void GameUi::saved()
{
    save_open_ = false;
}

void GameUi::start_game()
{
    state_ = State::InGame;
}

void GameUi::set_save_status(std::string status)
{
    save_status_ = std::move(status);
}

} // namespace lc1
