#include "lc1/game/character/character.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/ui/dialog-presentation.hpp"
#include "lc1/game/ui/translations.hpp"
#include "lc1/game/world/particle-system.hpp"
#include "lc1/text/glyph-atlas.hpp"
#include "lc1/text/text-layout.hpp"
#include "support/check.hpp"
#include "support/dialog-choice.hpp"
#include "support/fixtures.hpp"
#include "support/valley.hpp"

namespace tests {
void dialog_glyphs()
{
    using namespace lc1;
    DialogCatalog const catalog{"runtime/server/dialogs/catalog.yaml"};
    DialogPresentation const english{catalog, locale_path(Language::English)};
    DialogPresentation const chinese{catalog, locale_path(Language::SimplifiedChinese)};
    for (auto const &map : {Continent::make_prototype(), valley_fixture()})
        for (auto const &label : map.labels()) {
            auto const &en = english.names().sign(label.text_id);
            auto const &zh = chinese.names().sign(label.text_id);
            check(!en.empty() && !zh.empty() && en != zh,
                  "landmark signs have English and Chinese text");
        }
    auto const codepoints =
        text::ascii_codepoints() + hud_codepoints() + english.codepoints() + chinese.codepoints();
    DialogLine line{};
    line.dialog_id = "blacksmith";
    line.node_id = "offer";
    line.details.emplace_back(
        DialogCraft{{{game::wood.keyid, 1, 3}}, {{game::iron_helmet.keyid, 1}}, false});
    auto const en = english.speech(line);
    auto const zh = chinese.speech(line);
    check(en != zh && en.contains("1/3") && zh.contains("1/3") && zh.contains("2"),
          "same quote shows held, required and missing counts in both languages");
    check(english.response(line, "forge") != chinese.response(line, "forge"),
          "both clients resolve the same choice independently");
    line.details.clear();
    line.details.emplace_back(DialogWages{11, 22});
    line.details.emplace_back(
        DialogRecruitment{{ServiceType::Mercenary, 33, 44, 55},
                          6,
                          7,
                          false,
                          DialogRecruitment::Weapon{game::sword.keyid, 8.5F}});
    line.details.emplace_back(DialogSalvage{game::iron_helmet.keyid, 2, 5, 13, 26, false, true});
    for (auto const *messages : {&english, &chinese}) {
        auto const quote = messages->speech(line);
        for (auto const *number : {"11", "22", "33", "44", "55", "8.5", "26"})
            check(quote.contains(number), "localized terms retain gameplay values");
        check(messages->talk("{name}").contains("{name}"), "interaction prompt preserves the name");
    }
    lc1::text::GlyphAtlas const atlas{"runtime/client/assets/fonts/SourceHanSansCN-Regular.otf",
                                      {.codepoints = codepoints}};
    for (auto const cp : codepoints)
        if (cp > U' ')
            check(atlas.glyph(cp) != nullptr, "all localized HUD and dialog glyphs are available");
    std::vector<lc1::Vertex> vertices;
    for (auto const &value : {zh, chinese.response(line, "forge"), chinese.end_conversation()}) {
        vertices.clear();
        lc1::text::append_text(vertices, atlas, value, {.line_height = 32});
        check(!vertices.empty(), "localised dialogue is drawable");
    }
}

void presentation()
{
    auto const continent = lc1::Continent::make_present();
    (void)lc1::SimulationSettings::load("runtime/server");
    (void)lc1::EnvironmentDefinition::load("runtime/client/presentation/maps.yaml", continent);
    (void)lc1::ParticleEffects::load("runtime/client/presentation/effects.yaml");
}

void blacksmith_services()
{
    using namespace lc1::game;
    auto const continent = lc1::Continent::make_prototype();
    lc1::Character customer{
        continent, {.position = continent.spawn()}, {.keyid = 101, .name = "Customer"}};
    lc1::Character smith{
        continent, {.position = continent.spawn()}, {.keyid = 4, .name = "Blacksmith"}};
    lc1::DialogCatalog const catalog{"runtime/server/dialogs/catalog.yaml"};
    auto const script = catalog.select(customer, smith, lc1::DialogTrigger::Interaction);
    check(script == "blacksmith", "authored smith rule takes precedence over generic interactions");
    lc1::Dialog dialog{catalog.script(script)};
    auto const select = [&](std::string_view choice) {
        dialog.respond(customer, response_index(dialog, choice));
        auto const seconds = catalog.settings().line_seconds;
        dialog.update(seconds, false, seconds);
    };
    auto &bag = customer.bag();
    check(bag.add(pig_iron, 2) && bag.add(moneta, 6) && bag.add(wood, 1),
          "prepare materials for processing and forging");
    check(dialog.start(customer, smith), "open the smith's services");
    select("process");
    select("process_confirm");
    check(bag.quantity_of(iron.keyid) == 1 && bag.quantity_of(pig_iron.keyid) == 0,
          "the processing option uses the iron recipe");
    dialog.clear();
    check(dialog.start(customer, smith), "return to the smith with processed iron");
    select("ask");
    select("forge");
    check(bag.quantity_of(iron_helmet.keyid) == 1 && bag.total_weight() == iron_helmet.weight,
          "the forging option uses the helmet recipe");
    dialog.clear();
    check(dialog.start(customer, smith), "return to the smith with a helmet");
    select("salvage");
    select("review");
    select("confirm");
    check(bag.quantity_of(iron_helmet.keyid) == 0 &&
              bag.quantity_of(moneta.keyid) == iron_helmet.salvage_moneta,
          "the salvage option pays for the selected helmet");
}
} // namespace tests
