#include "widgets.hpp"
#include "lc1/game/resources/catalog.hpp"
#include <algorithm>
#include <cmath>

namespace lc1::ui {
void panel_heading(char const *title)
{
    ImGui::TextColored(accent, "%s", title);
    ImGui::Separator();
    ImGui::Spacing();
}

void unavailable_button(char const *label, char const *reason)
{
    ImGui::BeginDisabled();
    ImGui::Button(label);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", reason);
}

// Resolution-independent inventory artwork shared by rows, tooltips and detail cards.
void item_icon(game::ResourceDefinition const &resource, ImVec2 origin, float size)
{
    auto *draw = ImGui::GetWindowDrawList();
    auto const p = [=](float x, float y) {
        return ImVec2{origin.x + x * size, origin.y + y * size};
    };
    auto const line = [=](float x, float y, float x2, float y2, ImU32 color, float width = 0.035F) {
        draw->AddLine(p(x, y), p(x2, y2), color, size * width);
    };
    constexpr auto steel = IM_COL32(174, 192, 201, 255);
    constexpr auto edge = IM_COL32(223, 232, 227, 255);
    constexpr auto leather = IM_COL32(143, 92, 51, 255);
    constexpr auto gold = IM_COL32(221, 177, 85, 255);
    draw->AddRectFilled(origin, p(1, 1), IM_COL32(25, 31, 35, 255), size * 0.12F);
    switch (resource.keyid) {
    case 1:
        for (float y : {0.68F, 0.52F, 0.36F}) {
            draw->AddEllipseFilled(p(0.5F, y), {size * 0.29F, size * 0.14F}, gold);
            draw->AddEllipse(p(0.5F, y), {size * 0.23F, size * 0.09F}, IM_COL32(130, 88, 31, 255));
        }
        break;
    case 2:
        for (float y : {0.36F, 0.60F}) {
            line(0.25F, y + 0.1F, 0.7F, y - 0.05F, leather, 0.22F);
            draw->AddCircleFilled(p(0.25F, y + 0.1F), size * 0.11F, gold);
            draw->AddCircle(p(0.25F, y + 0.1F), size * 0.06F, leather);
        }
        break;
    case 3: {
        std::array points{p(0.17F, 0.65F), p(0.32F, 0.3F), p(0.74F, 0.25F), p(0.86F, 0.56F),
                          p(0.69F, 0.75F)};
        draw->AddConvexPolyFilled(points.data(), points.size(), steel);
        line(0.32F, 0.3F, 0.4F, 0.58F, edge);
        line(0.4F, 0.58F, 0.86F, 0.56F, edge);
        break;
    }
    case 4:
        draw->AddCircleFilled(p(0.5F, 0.46F), size * 0.29F, steel);
        draw->AddRectFilled(p(0.21F, 0.43F), p(0.79F, 0.78F), steel, size * 0.04F);
        line(0.29F, 0.51F, 0.71F, 0.51F, IM_COL32(30, 37, 42, 255), 0.08F);
        line(0.5F, 0.24F, 0.5F, 0.71F, edge, 0.05F);
        break;
    case 5: {
        std::array points{p(0.29F, 0.2F), p(0.43F, 0.28F), p(0.57F, 0.28F), p(0.71F, 0.2F),
                          p(0.8F, 0.43F), p(0.68F, 0.5F),  p(0.71F, 0.8F),  p(0.29F, 0.8F),
                          p(0.32F, 0.5F), p(0.2F, 0.43F)};
        draw->AddPolyline(points.data(), points.size(), steel, ImDrawFlags_Closed, size * 0.1F);
        draw->AddRectFilled(p(0.34F, 0.36F), p(0.66F, 0.77F), steel, size * 0.05F);
        line(0.5F, 0.35F, 0.5F, 0.73F, edge);
        break;
    }
    case 6:
        for (float x : {0.22F, 0.54F}) {
            draw->AddRectFilled(p(x, 0.22F), p(x + 0.18F, 0.7F), leather, size * 0.03F);
            draw->AddRectFilled(p(x, 0.61F), p(x + 0.27F, 0.8F), leather, size * 0.05F);
            line(x, 0.31F, x + 0.18F, 0.31F, gold);
        }
        break;
    case 1004:
        draw->PathArcTo(p(0.28F, 0.5F), size * 0.34F, -1.3F, 1.3F);
        draw->PathStroke(leather, 0, size * 0.055F);
        line(0.37F, 0.17F, 0.37F, 0.83F, edge, 0.018F);
        line(0.23F, 0.5F, 0.8F, 0.5F, steel, 0.02F);
        draw->AddTriangleFilled(p(0.86F, 0.5F), p(0.73F, 0.44F), p(0.73F, 0.56F), steel);
        break;
    case 1005:
        line(0.3F, 0.76F, 0.6F, 0.38F, steel, 0.18F);
        line(0.52F, 0.32F, 0.73F, 0.47F, gold, 0.16F);
        line(0.68F, 0.24F, 0.78F, 0.12F, gold, 0.025F);
        break;
    case 1006:
        line(0.37F, 0.84F, 0.58F, 0.38F, leather, 0.11F);
        draw->AddTriangleFilled(p(0.42F, 0.44F), p(0.65F, 0.1F), p(0.75F, 0.47F),
                                IM_COL32(239, 103, 35, 255));
        draw->AddTriangleFilled(p(0.49F, 0.46F), p(0.62F, 0.26F), p(0.68F, 0.48F),
                                IM_COL32(255, 216, 106, 255));
        break;
    default:
        line(0.31F, 0.73F, 0.74F, 0.23F, steel, 0.09F);
        draw->AddTriangleFilled(p(0.7F, 0.24F), p(0.8F, 0.16F), p(0.77F, 0.3F), edge);
        line(0.27F, 0.59F, 0.48F, 0.76F, gold, 0.06F);
        line(0.21F, 0.86F, 0.33F, 0.72F, leather, 0.07F);
        break;
    }
}

void item_summary(game::ResourceDefinition const &resource, std::uint32_t quantity)
{
    auto const origin = ImGui::GetCursorScreenPos();
    float const available = ImGui::GetContentRegionAvail().x;
    bool const side_by_side = available >= 230.0F;
    float const size = std::min(96.0F, available);
    item_icon(resource, origin, size);
    ImGui::Dummy({size, size});
    if (side_by_side)
        ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextWrapped("%s", resource.name.c_str());
    ImGui::Text("Quantity: %u", quantity);
    ImGui::Text("Each: %.2f kg", resource.weight / 1000.0);
    ImGui::Text("Stack: %.2f kg", quantity * (resource.weight / 1000.0));
    ImGui::EndGroup();
}

} // namespace lc1::ui
