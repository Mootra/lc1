#include "lc1/game/ui/character-panel.hpp"
#include "widgets.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>

namespace lc1 {
namespace {
CharacterSnapshot const *party_info(GameUiContext const &info, ImVec2 size,
                                    std::optional<std::uint32_t> &party_id,
                                    std::optional<CharacterId> &character_id)
{
    auto const player_id = info.world.players.at(info.player_id).character_id;
    auto const *player = &info.world.character(player_id);
    auto const *selected = player;
    auto parties = info.world.parties | std::views::filter([player_id](Party const &party) {
                       return party.leader() == player_id || party.has_member(player_id);
                   });
    auto current = std::ranges::find_if(
        parties, [&](Party const &party) { return party_id == party.keyid(); });
    if (current == parties.end())
        current = parties.begin();
    Party const *party = current != parties.end() ? &*current : nullptr;
    std::vector<CharacterSnapshot const *> people;
    auto const resolve_selection = [&] {
        people.clear();
        if (party) {
            party_id = party->keyid();
            if (party->leader())
                people.push_back(&info.world.character(*party->leader()));
            for (auto id : party->members())
                people.push_back(&info.world.character(id));
            for (auto id : party->captives())
                people.push_back(&info.world.character(id));
        }
        auto chosen = std::ranges::find_if(
            people, [&](auto const *person) { return character_id == CharacterId{person->keyid}; });
        if (chosen != people.end())
            selected = *chosen;
        else if (std::ranges::find(people, player) != people.end())
            selected = player;
        else if (!people.empty())
            selected = people.front();
    };
    resolve_selection();
    if (ImGui::BeginChild("Party info", size, ImGuiChildFlags_Borders)) {
        ui::panel_heading("PARTY");
        auto const preview = party ? std::format("Party {}", party->keyid()) : "No party";
        ImGui::SetNextItemWidth(-1.0F);
        if (ImGui::BeginCombo("##party", preview.c_str())) {
            for (auto const &candidate : parties) {
                auto const label = std::format("Party {}", candidate.keyid());
                if (ImGui::Selectable(label.c_str(), &candidate == party)) {
                    party = &candidate;
                    character_id.reset();
                }
            }
            ImGui::EndCombo();
        }
        resolve_selection();
        if (ImGui::BeginChild("Members", {0, 0})) {
            float const row_height = std::max(25.0F, ImGui::GetFrameHeight());
            for (auto const *person : people) {
                ImGui::PushID(static_cast<int>(person->keyid));
                auto name = person->name;
                if (person == player)
                    name += " (Me)";
                if (party->has_captive(CharacterId{person->keyid}))
                    name += " (Captive)";
                if (ImGui::Selectable(name.c_str(), person == selected, 0, {0, row_height}))
                    selected = person;
                if (CharacterId{person->keyid} == party->leader()) {
                    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFrameHeight());
                    ImGui::TextColored(ui::accent, "★");
                }
                ImGui::PopID();
            }
            if (people.empty())
                ImGui::TextDisabled("No party members.");
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    character_id = CharacterId{selected->keyid};
    return selected;
}

void character_details(CharacterSnapshot const &person, ImVec2 size)
{
    if (ImGui::BeginChild("Details", size, ImGuiChildFlags_Borders)) {
        ui::panel_heading("CHARACTER");
        auto const &config = person;
        ImGui::TextUnformatted(config.name.c_str());
        ImGui::Text("Age: %d   Level: %d", config.age, config.level);
        ImGui::Spacing();
        ImGui::TextWrapped("Faction: %s", person.faction.c_str());
        ImGui::Text("Party: %u", config.party_id);
        ImGui::Spacing();
        ImGui::TextDisabled("Background");
        ImGui::TextWrapped("No background provided.");
    }
    ImGui::EndChild();
}

void character_stats(WorldSnapshot const &world, CharacterSnapshot const &person, ImVec2 size)
{
    if (ImGui::BeginChild("Attributes", size, ImGuiChildFlags_Borders)) {
        ui::panel_heading("ATTRIBUTES");
        float armor = 0;
        for (auto const &[type, id] : person.equipment)
            armor += world.definitions->equipments.at(id).property().armor;
        ImGui::Text("Health: %.0f / %.0f%s", person.health, person.max_health,
                    person.dead ? " (Dead)" : "");
        ImGui::Text("Armor: %.1f", armor);
        ImGui::TextUnformatted("Strength: --    Agility: --");
        ImGui::Spacing();
        auto const order = person.companion_order;
        ImGui::Text("Order: %s", order == CompanionOrder::Follow ? "Follow"
                                 : order == CompanionOrder::Wait ? "Wait"
                                                                 : "None");
        ImGui::TextDisabled("-- = not available yet");
    }
    ImGui::EndChild();
}

game::ResourceDefinition const *inventory_panel(ItemList &list, game::Bag const &bag, ImVec2 size)
{
    if (ImGui::BeginChild("Inventory panel", size, ImGuiChildFlags_Borders)) {
        ui::panel_heading("INVENTORY");
        auto const used = bag.total_weight();
        auto const capacity = bag.max_weight();
        auto const weight = std::format("{:.2f} / {:.2f} kg", used / 1000.0, capacity / 1000.0);
        ImGui::ProgressBar(capacity ? static_cast<float>(used) / capacity : 0.0F, {-1, 0},
                           weight.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Backpack capacity. Changing backpacks is not available yet.");
        list.draw(bag, size.x, ImGui::GetFrameHeightWithSpacing());
        ui::unavailable_button("Transfer", "Inventory transfers are not available yet.");
    }
    ImGui::EndChild();
    return list.selection(bag);
}

bool draw_character_preview(CharacterSnapshot const &person, game::ResourceDefinition const *item,
                            bool &preview_item, ImVec2 size, std::uint64_t texture, float &yaw,
                            float &zoom)
{
    bool visible = ImGui::BeginChild("Character preview", size, ImGuiChildFlags_Borders);
    if (visible) {
        if (ImGui::RadioButton("Character", !preview_item))
            preview_item = false;
        ImGui::SameLine();
        ImGui::BeginDisabled(!item);
        if (ImGui::RadioButton("Item", preview_item))
            preview_item = true;
        ImGui::EndDisabled();
        ImGui::Separator();
        ImGui::TextUnformatted(preview_item && item ? item->name.c_str() : person.name.c_str());
        auto const available = ImGui::GetContentRegionAvail();
        float const height =
            std::min(std::max(1.0F, available.y - ImGui::GetFrameHeightWithSpacing()),
                     available.x * (768.0F / 512.0F));
        float const width = height * (512.0F / 768.0F);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available.x - width) * 0.5F);
        auto const image_origin = ImGui::GetCursorScreenPos();
        if (texture)
            ImGui::Image(texture, {width, height});
        ImGui::SetCursorScreenPos(image_origin);
        ImGui::InvisibleButton("Rotate character", {width, height});
        if (ImGui::IsItemHovered()) {
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                yaw = std::remainder(yaw + ImGui::GetIO().MouseDelta.x * 0.6F, 360.0F);
            zoom = std::clamp(zoom + ImGui::GetIO().MouseWheel * 0.08F, 0.7F, 1.5F);
        }
        if (ImGui::Button("Reset view")) {
            yaw = -20;
            zoom = 1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Drag to rotate");
    }
    ImGui::EndChild();
    return visible;
}

} // namespace

std::optional<CharacterPreviewRequest> CharacterPanel::draw(GameUiContext const &info,
                                                            GameUiActions &actions, bool &open)
{
    std::optional<CharacterPreviewRequest> preview;
    float const scale = ImGui::GetStyle().FontScaleMain;
    auto const *viewport = ImGui::GetMainViewport();
    ImVec2 const max_size{std::max(1.0F, viewport->WorkSize.x - 24.0F * scale),
                          std::max(1.0F, viewport->WorkSize.y - 24.0F * scale)};
    ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x * 0.5F,
                             viewport->WorkPos.y + viewport->WorkSize.y * 0.5F},
                            ImGuiCond_FirstUseEver, {0.5F, 0.5F});
    ImGui::SetNextWindowSize(
        {std::min(1240.0F * scale, max_size.x), std::min(780.0F * scale, max_size.y)},
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(
        {std::min(760.0F * scale, max_size.x), std::min(580.0F * scale, max_size.y)}, max_size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16 * scale, 16 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0F * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12 * scale, 8 * scale});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(24, 28, 31, 255));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(35, 40, 43, 255));
    ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(104, 86, 55, 255));
    if (ImGui::Begin("Character & inventory", &open, ImGuiWindowFlags_HorizontalScrollbar)) {
        auto const &controlled = info.world.player(info.player_id);
        ImGui::SetNextItemWidth(260.0F * ImGui::GetStyle().FontScaleMain);
        if (ImGui::BeginCombo("Control", controlled.name.c_str())) {
            for (auto const &candidate : info.world.characters) {
                bool const occupied =
                    std::ranges::any_of(info.world.players, [&](auto const &entry) {
                        return entry.second.character_id == CharacterId{candidate.keyid} &&
                               candidate.keyid != controlled.keyid;
                    });
                ImGui::BeginDisabled(candidate.dead || occupied);
                auto const label = std::format("{}##{}", candidate.name, candidate.keyid);
                if (ImGui::Selectable(label.c_str(), candidate.keyid == controlled.keyid))
                    actions.control_target = CharacterId{candidate.keyid};
                ImGui::EndDisabled();
            }
            ImGui::EndCombo();
        }
        if (auto giant = std::ranges::find(info.world.characters, 10U, &CharacterSnapshot::keyid);
            giant != info.world.characters.end() &&
            selected_character_.value_or(CharacterId{controlled.keyid}) ==
                CharacterId{giant->keyid}) {
            auto proportions = giant->proportions;
            ImGui::SetNextItemWidth(220);
            bool changed =
                ImGui::SliderFloat("Giant body scale", &proportions.scale, 0.001F, 100, "%.3fx",
                                   ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(220);
            changed |= ImGui::SliderFloat("Giant leg height", &proportions.leg_height_scale, 0.5F,
                                          3, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
            if (changed)
                actions.proportions = ProportionsRequest{CharacterId{giant->keyid}, proportions};
        }
        auto available = ImGui::GetContentRegionAvail();
        available.x = std::max(720.0F * scale, available.x);
        float const gap = ImGui::GetStyle().ItemSpacing.x;
        float const left = (available.x - gap * 2) * 0.34F;
        float const middle = (available.x - gap * 2) * 0.28F;
        float const right = available.x - gap * 2 - left - middle;
        float const top = std::clamp(available.y * 0.29F, 150.0F * scale, 210.0F * scale);
        float const bottom =
            std::max(240.0F * scale, available.y - top - ImGui::GetStyle().ItemSpacing.y);
        auto const previous_character = selected_character_;
        auto const *person = party_info(info, {left, top}, selected_party_, selected_character_);
        if (previous_character != selected_character_) {
            inventory_.reset_selection();
            equipment_ = {};
        }
        ImGui::SameLine();
        character_details(*person, {middle, top});
        ImGui::SameLine();
        character_stats(info.world, *person, {right, top});

        auto const *previous_resource = inventory_.selection(person->bag);
        auto const *resource = inventory_panel(inventory_, person->bag, {left, bottom});
        if (!resource)
            preview_item_ = false;
        if (resource && previous_resource != resource) {
            preview_item_ = true;
            preview_yaw_ = -20;
            preview_zoom_ = 1;

            equipment_.select(*resource, *info.world.definitions);
        }
        ImGui::SameLine();
        if (draw_character_preview(*person, resource, preview_item_, {middle, bottom},
                                   info.character_preview_texture, preview_yaw_, preview_zoom_))
            preview = CharacterPreviewRequest{
                CharacterId{person->keyid}, preview_yaw_, preview_zoom_,
                preview_item_ && resource ? std::optional{resource->keyid} : std::nullopt};
        ImGui::SameLine();
        equipment_.draw(*person, {right, bottom}, resource, info, actions);
    }
    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
    return preview;
}

} // namespace lc1
