#include "lc1/game/ui/game-ui.hpp"

#include "lc1/game/world/world-presentation.hpp"
#include "lc1/text/text-layout.hpp"
#include <format>

namespace lc1 {
std::vector<ScreenTextItem> GameUi::screen_labels(WorldSnapshot const &world, PlayerId observer,
                                                  GpuFont const &font, FrameExtent extent,
                                                  GameLocation location) const
{
    auto const [w, h] = extent;
    auto const &player = world.players.at(observer);
    auto const &character = world.character(player.character_id);

    std::vector<ScreenTextItem> labels;

    labels.push_back(ScreenTextItem{
        .text = std::format("{} | {} / {}", character.name, location.region, location.place),
        .position = {24.0F, 46.0F},
        .line_height = 22.0F,
    });

    labels.push_back(ScreenTextItem{
        .text =
            std::format("Party: {} companions", world.party(character.party_id).members().size()),
        .position = {24.0F, 78.0F},
        .line_height = 22.0F,
    });
    labels.push_back(
        ScreenTextItem{.text = save_status_, .position = {24.0F, 108.0F}, .line_height = 22.0F});

    if (world.player(observer).pose.debug_flying)
        labels.push_back(ScreenTextItem{.text = "Flight | Space: up | Ctrl: down | P: off",
                                        .position = {24.0F, 138.0F},
                                        .line_height = 22.0F});

    auto const *dialog = player.dialog ? &*player.dialog : nullptr;
    if (!player.interaction_target.empty() && !dialog) {
        ScreenTextItem interact_text{
            .text = std::format("Press F to interact with {}", player.interaction_target),
            .line_height = font.atlas().line_height_for_em(32),
        };
        auto const metrics =
            text::measure_text(font.atlas(), interact_text.text, interact_text.line_height);
        interact_text.position = {(w - metrics.width) * 0.5F, (h - metrics.height) * 0.5F};
        labels.push_back(interact_text);
    }

    if (dialog) {
        ScreenTextItem item{
            .text = std::format("{}: {}", dialog->speaker, dialog->speech),
            .line_height = font.atlas().line_height_for_em(32),
        };
        auto const metrics = text::measure_text(font.atlas(), item.text, item.line_height);
        item.position = {(extent.width - metrics.width) * 0.5F, extent.height * 0.7};
        labels.push_back(item);

        labels.push_back(ScreenTextItem{
            .text = "F: End conversation", .position = {24.0F, 138.0F}, .line_height = 22.0F});
        for (auto const &[index, response] :
             std::views::zip(std::views::iota(0), dialog->responses)) {
            ScreenTextItem response_item{
                .text = std::format("{}. {}", index + 1, response),
                .line_height = font.atlas().line_height_for_em(24),
            };
            auto const response_metrics =
                font.atlas().measure(response_item.text, response_item.line_height);
            response_item.position = {(extent.width - response_metrics.width) * 0.5F,
                                      extent.height * 0.7 + metrics.height +
                                          index * response_metrics.height};
            labels.push_back(response_item);
        }
    }

    return labels;
}

} // namespace lc1
