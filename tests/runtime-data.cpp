#include "lc1/game/character/character.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/game/world/particle-system.hpp"
#include "lc1/text/glyph-atlas.hpp"
#include "lc1/text/text-layout.hpp"
#include "support/check.hpp"
#include "support/dialog-choice.hpp"
#include "support/fixtures.hpp"

namespace tests {
void dialog_glyphs()
{
    lc1::DialogCatalog const catalog{fixtures / "dialogs/unicode/catalog.yaml"};
    auto const codepoints = catalog.codepoints();
    lc1::text::GlyphAtlas const atlas{"runtime/client/assets/fonts/SourceHanSansCN-Regular.otf",
                                      {.codepoints = codepoints}};
    std::vector<lc1::Vertex> vertices;
    lc1::text::append_text(vertices, atlas, "牛逼再见", {.line_height = 32});
    check(vertices.size() == 24, "dialog-only Chinese speech and answers produce glyphs");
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
