#pragma once
#include "lc1/game/resources/resource.hpp"
#include <imgui.h>

namespace lc1::ui {
inline constexpr ImVec4 accent{0.83F, 0.69F, 0.43F, 1.0F};
void panel_heading(char const *title);
void unavailable_button(char const *label, char const *reason);
void item_icon(game::ResourceDefinition const &resource, ImVec2 origin, float size);
void item_summary(game::ResourceDefinition const &resource, std::uint32_t quantity);
} // namespace lc1::ui
