#include "lc1/game/ui/game-ui.hpp"

#include "lc1/game/ui/music-browser.hpp"
#include "lc1/game/world/world-presentation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <imgui.h>

namespace lc1 {
namespace {
float ui_scale()
{
    return ImGui::GetStyle().FontScaleMain;
}

// Layer-based volumetric cloud controls. Values are clamped to what the renderer
// validates at registration: an out-of-range edit must not turn into a fatal error on
// the next frame.
void clouds(lc1::CloudSettings *settings)
{
    if (settings == nullptr)
        return;
    auto &clouds = *settings;
    if (!ImGui::CollapsingHeader("Volumetric clouds"))
        return;
    ImGui::Checkbox("Enabled", &clouds.enabled);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Coverage", &clouds.coverage, 0.02F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Density", &clouds.density, 0.0F, 3.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Brightness", &clouds.radiance_scale, 0.5F, 8.0F, "x%.1f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Cloud bottom", &clouds.bottom, 200.0F, 7900.0F, "%.0f m",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Cloud top", &clouds.top, 300.0F, 8000.0F, "%.0f m",
                       ImGuiSliderFlags_AlwaysClamp);
    // The renderer requires a layer with thickness; keep the two fields ordered here
    // instead of letting the next registration fail.
    clouds.top = std::max(clouds.top, clouds.bottom + 100.0F);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Shape scale", &clouds.noise_scale, 1000.0F, 120000.0F, "%.0f m",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Detail", &clouds.detail_strength, 0.0F, 1.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Extinction", &clouds.extinction, 0.002F, 0.08F, "%.3f /m",
                       ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat("Anisotropy", &clouds.anisotropy, -0.9F, 0.9F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    ImGui::SliderFloat3("Wind (m/s)", &clouds.wind_velocity.x, -40.0F, 40.0F, "%.1f",
                        ImGuiSliderFlags_AlwaysClamp);
    constexpr std::array<char const *, 5> const debug_names{"Off", "Density", "Sun transmittance",
                                                            "View transmittance", "Step count"};
    int debug = static_cast<int>(clouds.debug);
    ImGui::SetNextItemWidth(180.0F * ui_scale());
    if (ImGui::Combo("Debug view", &debug, debug_names.data(),
                     static_cast<int>(debug_names.size())))
        clouds.debug = static_cast<lc1::CloudSettings::Debug>(debug);
}

} // namespace

void GameUi::debug_panel(GameUiContext const &info, GameUiActions &actions)
{
    float const scale = ui_scale();
    ImGui::SetNextWindowSize({380.0F * scale, 710.0F * scale}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({300.0F * scale, 0.0F}, {FLT_MAX, FLT_MAX});
    ImGui::Begin("lc1 debug info");
    auto const [width, height] = info.window.framebuffer_extent();
    ImGui::TextUnformatted(std::format("Window size: {}x{}", width, height).c_str());
    ImGui::TextUnformatted(std::format("FPS: {}", ImGui::GetIO().Framerate).c_str());
    ImGui::TextUnformatted(std::format("Lighting: {}", info.presentation.lighting_name()).c_str());
    ImGui::Text("Exposure: %.2f", info.presentation.output().exposure);
    auto const minutes = static_cast<int>(info.presentation.time_of_day() * 60.0);
    ImGui::Text("Time: %02d:%02d", minutes / 60, minutes % 60);
    ImGui::TextUnformatted("Time rate");
    ImGui::SameLine();
    float rate = info.presentation.time_rate();
    ImGui::SetNextItemWidth(90.0F * scale);
    bool changed = ImGui::InputFloat("##time-rate-input", &rate, 0, 0, "%.2f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F * scale);
    changed |= ImGui::SliderFloat("##time-rate-slider", &rate, 0.01F, 100.0F, "%.2fx",
                                  ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    if (changed && std::isfinite(rate))
        actions.time_rate = std::clamp(rate, 0.01F, 100.0F);
    float flight_speed = info.debug_flight_speed;
    if (ImGui::SliderFloat("Flight speed", &flight_speed, 0.1F, 100.0F, "%.2fx",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp))
        actions.debug_flight_speed = flight_speed;
    int density = info.presentation.grass_density();
    auto const density_label = std::format("{}%%", density * 25);
    if (ImGui::SliderInt("Grass density", &density, 0, 8, density_label.c_str(),
                         ImGuiSliderFlags_AlwaysClamp))
        actions.grass_density = std::clamp(density, 0, 8);
    if (info.fog) {
        auto &fog = *info.fog;
        ImGui::Checkbox("Fog", &fog.enabled);
        ImGui::BeginDisabled(!fog.enabled);
        float start = fog.start;
        float end = fog.end;
        bool fog_changed = ImGui::DragFloat("Fog start (m)", &start, 10, 0, end - 1, "%.0f",
                                            ImGuiSliderFlags_AlwaysClamp);
        fog_changed |= ImGui::DragFloat("Fog end (m)", &end, 25, start + 1, 1000000, "%.0f",
                                        ImGuiSliderFlags_AlwaysClamp);
        if (fog_changed && std::isfinite(start) && std::isfinite(end) && start >= 0 &&
            end > start) {
            fog.start = start;
            fog.end = end;
        }
        ImGui::EndDisabled();
    }
    clouds(info.clouds);
    if (ImGui::Button("Save game (F6)"))
        open_save(info.current_save);
    if (ImGui::Button("Load game")) {
        open_load();
        actions.refresh_saves = true;
    }
    ImGui::TextUnformatted(save_status_.c_str());
    ImGui::TextUnformatted(
        std::format("Showcase motion: {}", info.presentation.showcase_animated() ? "on" : "off")
            .c_str());
    auto const &interaction_target = info.world.players.at(info.player_id).interaction_target;
    ImGui::TextUnformatted(std::format("interaction_target: {}", interaction_target.empty()
                                                                     ? "not found"
                                                                     : interaction_target)
                               .c_str());

    if (ImGui::Button("Close (Esc)"))
        state_ = State::InGame;

    info.music.controls();

    ImGui::End();
}

} // namespace lc1
