#include "lc1/game/ui/equipment-panel.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "widgets.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <ranges>

namespace lc1 {
namespace {
struct Slot {
    char const *name;
    std::optional<EquipmentType> armor;
};

constexpr std::array slots{Slot{"Head", EquipmentType::Head}, Slot{"Body", EquipmentType::Body},
                           Slot{"Feet", EquipmentType::Foot}, Slot{"Main hand", std::nullopt}};
} // namespace

void EquipmentPanel::select(game::ResourceDefinition const &resource,
                            WorldDefinitions const &definitions)
{
    std::optional<EquipmentType> armor;
    if (auto it = definitions.equipments.find(resource.keyid); it != definitions.equipments.end())
        armor = it->second.type();
    else if (!definitions.weapons.contains(resource.keyid))
        return;
    auto const found = std::ranges::find(slots, armor, &Slot::armor);
    if (found != slots.end()) {
        slot_ = static_cast<int>(found - slots.begin());
        target_ = static_cast<float>(slot_);
    }
}

void EquipmentPanel::draw(CharacterSnapshot const &person, ImVec2 size,
                          game::ResourceDefinition const *resource, GameUiContext const &info,
                          GameUiActions &actions)
{
    auto const armor = resource ? info.world.definitions->equipments.find(resource->keyid)
                                : info.world.definitions->equipments.end();
    auto const weapon = resource ? info.world.definitions->weapons.find(resource->keyid)
                                 : info.world.definitions->weapons.end();
    if (ImGui::BeginChild("Equipment details", size, ImGuiChildFlags_Borders)) {
        float const scale = ImGui::GetStyle().FontScaleMain;
        ui::panel_heading("EQUIPMENT");
        float const gap = ImGui::GetStyle().ItemSpacing.x;
        float const slots_width = 86.0F * scale;
        float const cards_width =
            std::max(100.0F, ImGui::GetContentRegionAvail().x - slots_width - gap);
        float const content_height =
            std::max(160.0F * scale,
                     ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2);
        float const slot_height = 58.0F * scale;
        // Draw slots first so a click updates both detail cards in the same frame.
        auto const start = ImGui::GetCursorPos();
        ImGui::SetCursorPosX(start.x + cards_width + gap);
        if (ImGui::BeginChild("Slots", {slots_width, content_height})) {
            ImGui::TextDisabled("SLOTS");
            // Keep positions unwrapped so crossing Head/Main hand follows the same short slide.
            position_ +=
                (target_ - position_) * (1.0F - std::exp(-14.0F * ImGui::GetIO().DeltaTime));
            if (std::abs(target_ - position_) < 0.001F)
                position_ = target_;
            float const step = slot_height + ImGui::GetStyle().ItemSpacing.y;
            if (ImGui::BeginChild("Slot wheel", {0, step * 3}, ImGuiChildFlags_None,
                                  ImGuiWindowFlags_NoScrollbar |
                                      ImGuiWindowFlags_NoScrollWithMouse)) {
                auto const origin = ImGui::GetCursorPos();
                int const center = static_cast<int>(std::floor(position_));
                int const count = static_cast<int>(slots.size());
                for (int position = center - 2; position <= center + 3; ++position) {
                    int const i = (position % count + count) % count;
                    float const y = origin.y + (position - position_ + 1) * step;
                    if (y + slot_height <= origin.y || y >= origin.y + step * 3)
                        continue;
                    ImGui::SetCursorPos({origin.x, y});
                    ImGui::PushID(position);
                    if (ImGui::Selectable(slots[i].name, slot_ == i, 0, {0, slot_height})) {
                        slot_ = i;
                        target_ = static_cast<float>(position);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndChild();
        ImGui::SetCursorPos(start);
        auto const worn_armor = [&](EquipmentType type) -> game::ResourceDefinition const * {
            auto const found = person.equipment.find(type);
            return found == person.equipment.end() ? nullptr : game::find_resource(found->second);
        };
        auto const *main_hand = person.main_hand ? game::find_resource(*person.main_hand) : nullptr;
        game::ResourceDefinition const *current = nullptr;
        if (slot_ >= 0)
            current = slots[slot_].armor ? worn_armor(*slots[slot_].armor) : main_hand;
        if (ImGui::BeginChild("Item cards", {cards_width, content_height})) {
            float const card_height =
                std::max(70.0F * scale, (ImGui::GetContentRegionAvail().y - gap) * 0.5F);
            if (current) {
                if (ImGui::BeginChild("Equipped item", {0, card_height}, ImGuiChildFlags_Borders)) {
                    ImGui::TextColored(ui::accent, "CURRENT / %s", slots[slot_].name);
                    ImGui::TextUnformatted(current->name.c_str());
                    if (slots[slot_].armor) {
                        ImGui::Text(
                            "Armor: %.1f",
                            info.world.definitions->equipments.at(current->keyid).property().armor);
                    }
                    else {
                        auto const &equipped = info.world.definitions->weapons.at(current->keyid);
                        if (equipped.action() == WeaponAction::Torch)
                            ImGui::TextUnformatted(person.dead ? "Extinguished" : "Burning");
                        else if (equipped.action() == WeaponAction::ToggleLight)
                            ImGui::TextUnformatted(person.flashlight_on ? "Light: on"
                                                                        : "Light: off");
                        else {
                            ImGui::Text("Attack: %.1f", equipped.property().attack);
                            ImGui::Text("Range: %.1f m", equipped.property().range);
                        }
                    }
                }
                ImGui::EndChild();
            }
            if (resource) {
                if (ImGui::BeginChild("Selected equipment", {0, 0}, ImGuiChildFlags_Borders)) {
                    ImGui::TextColored(ui::accent, "SELECTED ITEM");
                    ui::item_summary(*resource, person.bag.quantity_of(resource->keyid));
                    if (resource->keyid == game::wood.keyid)
                        ImGui::TextWrapped("Timber for forging and crafting.");
                    else if (resource->keyid == game::pig_iron.keyid)
                        ImGui::TextWrapped("Raw iron for the blacksmith's forge.");
                    else if (resource->keyid == game::moneta.keyid)
                        ImGui::TextWrapped("Coins used for goods and services.");
                    if (armor != info.world.definitions->equipments.end()) {
                        ImGui::Text("Slot: %s",
                                    std::string{to_string(armor->second.type())}.c_str());
                        ImGui::Text("Armor: %.1f", armor->second.property().armor);
                    }
                    if (weapon != info.world.definitions->weapons.end()) {
                        ImGui::TextUnformatted("Slot: Main hand");
                        if (weapon->second.action() == WeaponAction::ToggleLight)
                            ImGui::TextUnformatted("Left click: toggle light");
                        else if (weapon->second.action() == WeaponAction::Torch)
                            ImGui::TextWrapped("Burns while held. Lights the surrounding area.");
                        else {
                            ImGui::Text("Attack: %.1f", weapon->second.property().attack);
                            ImGui::Text("Range: %.1f m", weapon->second.property().range);
                        }
                    }
                }
                ImGui::EndChild();
            }
        }
        ImGui::EndChild();
        bool const controllable = info.world.can_manage_equipment(info.player_id, person);
        bool const wearable = armor != info.world.definitions->equipments.end() ||
                              weapon != info.world.definitions->weapons.end();
        auto const *replaced = armor != info.world.definitions->equipments.end()
                                   ? worn_armor(armor->second.type())
                                   : main_hand;
        bool const can_equip =
            controllable && wearable && person.bag.can_exchange(resource, replaced);
        ImGui::BeginDisabled(!can_equip);
        if (ImGui::Button("Equip"))
            actions.equipment = EquipmentRequest{CharacterId{person.keyid}, resource->keyid, true};
        ImGui::EndDisabled();
        if (controllable && wearable && !can_equip &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Not enough backpack capacity to stow the equipped item.");
        ImGui::SameLine();
        bool const can_unequip =
            controllable && current && person.bag.can_exchange(nullptr, current);
        ImGui::BeginDisabled(!can_unequip);
        if (ImGui::Button("Unequip"))
            actions.equipment = EquipmentRequest{CharacterId{person.keyid}, current->keyid, false};
        ImGui::EndDisabled();
        if (controllable && current && !can_unequip &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Not enough backpack capacity.");
        ImGui::SameLine();
        ui::unavailable_button("Save preset", "Equipment presets are not available yet.");
        ui::unavailable_button("Apply preset", "Equipment presets are not available yet.");
    }
    ImGui::EndChild();
}

} // namespace lc1
