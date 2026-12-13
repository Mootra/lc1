#pragma once

#include "lc1/game/player/equipment-request.hpp"
#include "lc1/game/player/player-character-controller.hpp"
#include "lc1/game/world/world-snapshot.hpp"
#include "lc1/platform/window.hpp"
#include "lc1/vk/render/volumetric-clouds.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lc1 {
class MusicBrowser;
struct FogSettings;
class PlayerView;
class WorldPresentation;

struct GameUiContext {
    WorldSnapshot const &world;
    PlayerId player_id;
    WorldPresentation const &presentation;
    PlayerView const &player_view;
    Window const &window;
    MusicBrowser &music;
    std::span<std::string const> saves;
    std::string_view current_save;
    float debug_flight_speed = 1;
    // Live renderer configuration; null when the caller does not render clouds.
    CloudSettings *clouds = nullptr;
    FogSettings *fog = nullptr;
    std::uint64_t character_preview_texture = 0;
};

struct GameUiActions {
    std::optional<std::string> save;
    std::optional<std::string> load;
    bool refresh_saves = false;
    bool start = false;
    bool quit = false;
    std::optional<float> volume;
    std::optional<float> time_rate;
    std::optional<int> grass_density;
    std::optional<float> debug_flight_speed;
    std::optional<EquipmentRequest> equipment;
    std::optional<CharacterId> control_target;
    std::optional<ProportionsRequest> proportions;
};

struct CharacterPreviewRequest {
    CharacterId character;
    float yaw;
    float zoom;
    std::optional<std::uint32_t> resource;
};

} // namespace lc1
