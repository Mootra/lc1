#include "lc1/game/ui/item-list.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "widgets.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <ranges>

namespace lc1 {
void ItemList::reset_selection()
{
    selected_.reset();
    order_.clear();
}

void ItemList::set_category(Category category)
{
    category_ = category;
    reset_selection();
}

game::ResourceDefinition const *ItemList::selection(game::Bag const &bag) const
{
    return selected_ && bag.quantity_of(*selected_) ? game::find_resource(*selected_) : nullptr;
}

std::vector<game::ResourceStack> ItemList::items(game::Bag const &bag, std::string_view query) const
{
    std::vector<game::ResourceStack> items;
    for (auto const &[keyid, quantity] : bag.quantities()) {
        auto const *resource = game::find_resource(keyid);
        bool const equipment = resource->category == game::ResourceCategory::Equipment;
        if (category_ == Category::All || (category_ == Category::Equipment && equipment) ||
            (category_ == Category::Items && !equipment))
            items.push_back({keyid, quantity});
    }
    std::ranges::sort(items, [&](auto const &left, auto const &right) {
        auto const l = std::ranges::find(order_, left.keyid);
        auto const r = std::ranges::find(order_, right.keyid);
        if (l != r && (l != order_.end() || r != order_.end()))
            return l < r;
        auto const *a = game::find_resource(left.keyid);
        auto const *b = game::find_resource(right.keyid);
        if (a->category != b->category)
            return a->category < b->category;
        if (a->weight != b->weight)
            return a->weight < b->weight;
        return left.keyid < right.keyid;
    });
    if (!query.empty()) {
        std::erase_if(items, [&](auto const &item) {
            auto const &name = game::find_resource(item.keyid)->name;
            return std::search(name.begin(), name.end(), query.begin(), query.end(),
                               [](unsigned char a, unsigned char b) {
                                   return std::tolower(a) == std::tolower(b);
                               }) == name.end();
        });
    }
    return items;
}

void ItemList::move_before(game::Bag const &bag, std::uint32_t source, std::uint32_t target)
{
    if (source == target)
        return;
    // Reorder the entire category so filtering cannot discard hidden rows.
    auto const all = items(bag);
    if (std::ranges::find(all, source, &game::ResourceStack::keyid) == all.end() ||
        std::ranges::find(all, target, &game::ResourceStack::keyid) == all.end())
        return;
    order_.clear();
    for (auto const &entry : all) {
        if (entry.keyid == source)
            continue;
        if (entry.keyid == target)
            order_.push_back(source);
        order_.push_back(entry.keyid);
    }
}

void ItemList::draw(game::Bag const &bag, float width, float footer)
{
    auto const *selected = selection(bag);
    constexpr std::array names{"All", "Equipment", "Items"};
    float const tab_height = std::max(26.0F, ImGui::GetFrameHeight());
    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
        if (i)
            ImGui::SameLine();
        if (ImGui::Selectable(
                names[i], category_ == static_cast<Category>(i), 0,
                {std::max(1.0F, (width - 56.0F * ImGui::GetStyle().FontScaleMain) / 3),
                 tab_height})) {
            set_category(static_cast<Category>(i));
            selected = nullptr;
        }
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##inventory-search", "Search items...", search_.data(),
                             search_.size());
    auto const visible = items(bag, search_.data());
    if (ImGui::BeginChild("Items", {0, -footer}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
        float const scale = ImGui::GetStyle().FontScaleMain;
        float const icon_size = 34.0F * scale;
        float const icon_margin = 5.0F * scale;
        float const text_offset = 48.0F * scale;
        float const text_margin = 5.0F * scale;
        float const row_height = std::max({54.0F * scale, icon_size + icon_margin * 2.0F,
                                           text_margin * 2.0F + ImGui::GetTextLineHeight() * 2.0F});
        for (auto const &item : visible) {
            auto const *resource = game::find_resource(item.keyid);
            ImGui::PushID(static_cast<int>(item.keyid));
            auto const position = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##item", selected == resource, 0, {0, row_height}))
                selected = resource;
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("INVENTORY_ORDER", &item.keyid, sizeof(item.keyid));
                ImGui::TextUnformatted(resource->name.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (auto const *payload = ImGui::AcceptDragDropPayload("INVENTORY_ORDER")) {
                    auto const source = *static_cast<std::uint32_t const *>(payload->Data);
                    move_before(bag, source, item.keyid);
                }
                ImGui::EndDragDropTarget();
            }
            bool show_details = false;
            if (ImGui::BeginPopupContextItem("Item actions")) {
                show_details = ImGui::MenuItem("Details");
                ImGui::BeginDisabled();
                ImGui::MenuItem("Discard");
                ImGui::EndDisabled();
                ImGui::TextDisabled("World item drops are not available yet.");
                ImGui::EndPopup();
            }
            if (show_details)
                ImGui::OpenPopup("Item details");
            if (ImGui::BeginPopup("Item details")) {
                ui::item_summary(*resource, item.quantity);
                ImGui::EndPopup();
            }
            auto *draw = ImGui::GetWindowDrawList();
            ui::item_icon(*resource, {position.x + icon_margin, position.y + icon_margin},
                          icon_size);
            if (ImGui::IsItemHovered() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                ImGui::BeginTooltip();
                ui::item_summary(*resource, item.quantity);
                ImGui::EndTooltip();
            }
            draw->AddText({position.x + text_offset, position.y + text_margin},
                          ImGui::GetColorU32(ImGuiCol_Text), resource->name.c_str());
            auto const detail = std::format("x{}   {:.2f} kg", item.quantity,
                                            item.quantity * (resource->weight / 1000.0));
            draw->AddText(
                {position.x + text_offset, position.y + text_margin + ImGui::GetTextLineHeight()},
                ImGui::GetColorU32(ImGuiCol_Text), detail.c_str());
            ImGui::PopID();
        }
        if (visible.empty())
            ImGui::TextWrapped("No items in this category.");
    }
    ImGui::EndChild();
    selected_ = selected ? std::optional{selected->keyid} : std::nullopt;
}

} // namespace lc1
