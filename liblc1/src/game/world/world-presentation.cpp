#include "lc1/game/world/world-presentation.hpp"
#include "lc1/error.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/image.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "lc1/text/utf8.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <limits>
#include <spdlog/spdlog.h>
#include <utility>

namespace lc1 {
namespace {
// One font per frame, and its atlas is fixed once constructed: the face has to cover every
// script save data can hold, because the atlas requests only the codepoints that will be
// drawn. `runtime/client/assets/` is versioned via Git LFS; see
// docs/text-rendering.md.
constexpr std::string_view font_file = "fonts/SourceHanSansCN-Regular.otf";

DialogPresentation load_world_text(DialogCatalog const &dialogs, Continent const &continent,
                                   Language language)
{
    DialogPresentation result{dialogs, locale_path(language)};
    for (auto const &label : continent.labels())
        result.names().sign(label.text_id);
    return result;
}

std::optional<DialogPresentation> load_chinese_dialogs(DialogCatalog const &dialogs,
                                                       Continent const &continent)
{
    try {
        return load_world_text(dialogs, continent, Language::SimplifiedChinese);
    }
    catch (Error const &error) {
        spdlog::warn("[dialog] {}. Using English.", error.diagnostic());
        return std::nullopt;
    }
}

// Include every possible dialog branch before the fixed atlas is uploaded.
std::u32string font_codepoints(WorldSnapshot const &world, DialogPresentation const &english,
                               std::optional<DialogPresentation> const &chinese)
{
    std::u32string codepoints = text::ascii_codepoints() + hud_codepoints();
    codepoints.append(english.codepoints());
    if (chinese)
        codepoints.append(chinese->codepoints());
    auto const append = [&codepoints](std::string_view name) {
        codepoints.append(text::decode_utf8(name));
    };
    for (auto const &character : world.characters)
        append(character.name);
    return codepoints;
}

} // namespace

WorldPresentation::WorldPresentation(Device const &device, std::filesystem::path const &asset_root,
                                     std::filesystem::path const &presentation_root,
                                     Continent const &continent, WorldSnapshot const &world,
                                     OutputSettings output, PlayerId observer,
                                     DialogCatalog const &dialogs)
    : world_(&world), continent_(&continent), observer_(observer),
      english_dialogs_(load_world_text(dialogs, continent, Language::English)),
      chinese_dialogs_(load_chinese_dialogs(dialogs, continent)),
      font_{device, text::GlyphAtlas{asset_root / font_file,
                                     {.codepoints = font_codepoints(world, english_dialogs_,
                                                                    chinese_dialogs_)}}},
      white_{device, Image::load_from_file(asset_root / "textures/prototype-white.png"),
             TextureColorSpace::Srgb},
      resources_(device, asset_root, world.characters),
      tree_models_(TreeModels::load(presentation_root / "trees.yaml")),
      continent_view_{
          device,
          white_,
          continent,
          world.player(observer).pose.position(),
          tree_models_.forest(resources_),
          BuildingModels::load(presentation_root / "buildings.yaml", continent, resources_)},
      environment_(EnvironmentDefinition::load(presentation_root / "maps.yaml", continent)),
      particles_(ParticleEffects::load(presentation_root / "effects.yaml")),
      items_(presentation_root / "items.yaml", *world.definitions, resources_),
      trees_(tree_models_, world.trees, scene_, resources_, items_),
      ore_(world.ore_nodes, scene_, items_), characters_(world, observer), output_(output),
      audio_rate_(world.time_rate), audio_(environment_.definition(), asset_root, world.time_rate)
{
    output_.bloom_strength = 0.12F;

    characters_.sync(scene_, resources_, items_);
    sun_ = scene_.add_light(to_light(scene::DirectionalLight{}));
    lights_.push_back(sun_);
    for (auto const &light : environment_.definition().lights)
        lights_.push_back(scene_.add_light(light));

    for (std::uint32_t i = 0; i < continent.foundations().size(); ++i) {
        auto const &f = continent.foundations()[i];
        if (!std::ranges::contains(environment_.definition().wall_torches, f.appearance.model))
            continue;
        auto const center = (f.bounds.min + f.bounds.max) * .5F;
        auto const depth = (f.bounds.max - f.bounds.min)[f.appearance.quarter_turns % 2 ? 0 : 1];
        auto mount = glm::translate(glm::mat4{1}, glm::vec3{center.x, f.bottom, center.y});
        mount = glm::rotate(mount, f.appearance.quarter_turns * glm::half_pi<float>(),
                            glm::vec3{0, 1, 0});
        // Sink the foot into the wall beside the door and lean the flame out over the lane.
        mount = glm::translate(mount, glm::vec3{1.3F, 1.95F, depth * .5F + .08F});
        auto model = items_.model(game::torch.keyid);
        model.state.world_transform = glm::rotate(mount, .85F, glm::vec3{1, 0, 0});
        wall_torches_.push_back({i + 1, scene_.add_model(std::move(model)), scene_.add_light({})});
    }

    for (auto const &draw : continent_view_.draw_items())
        terrain_models_.push_back(scene_.add_model(draw));

    update_scene(0, {});

    spdlog::info("[presentation] ready characters={} model_resources={} draws={}",
                 world.characters.size(), resources_.size(), scene_.draw_count());
}

scene::Model const &WorldPresentation::character_model(std::uint32_t keyid) const
{
    return characters_.character_model(keyid);
}

scene::Model const *WorldPresentation::weapon_model(std::uint32_t keyid) const
{
    return characters_.weapon_model(keyid);
}

glm::mat4 WorldPresentation::observer_eye_transform() const
{
    return characters_.observer_eye_transform();
}

CharacterPreview WorldPresentation::character_preview(CharacterId id, float yaw, float zoom) const
{
    return characters_.preview(id, yaw, zoom);
}

CharacterPreview WorldPresentation::item_preview(std::uint32_t id, float yaw, float zoom) const
{
    return items_.preview(id, yaw, zoom);
}

scene::Scene const &WorldPresentation::scene() const
{
    return scene_;
}

bool WorldPresentation::update_scene(float delta_seconds, WorldPresentationInput const &input)
{
    auto const position = world_->player(observer_).pose.position();
    bool const settled =
        continent_view_.stream(scene_, world_->terrain, terrain_models_,
                               input.map_focus.value_or(position), input.camera_position);

    continent_view_.sync_water(scene_, world_->water, delta_seconds);
    items_.update(scene_, position, world_->dropped_items);
    std::size_t used = 0;
    auto show_arrow = [&](glm::vec3 tip, glm::vec3 direction) {
        if (used == arrows_.size())
            arrows_.push_back(scene_.add_model(items_.model(game::arrow.keyid)));
        auto &state = arrows_[used++]->state;
        state.visible = true;
        state.world_transform = glm::translate(glm::mat4{1}, tip) *
                                glm::mat4_cast(glm::rotation(glm::vec3{0, 0, -1}, direction));
    };
    for (auto const &a : world_->arrows)
        if (glm::dot(a.velocity, a.velocity) > 0)
            show_arrow(a.position, glm::normalize(a.velocity));
    for (auto const &actor : world_->characters)
        if (actor.bow_draw)
            show_arrow(actor.pose.eye_position() +
                           actor.bow_aim * (1.11F - .31F * *actor.bow_draw) - glm::vec3{0, .12F, 0},
                       actor.bow_aim);
    for (; used < arrows_.size(); ++used)
        arrows_[used]->state.visible = false;
    ore_.update(world_->ore_nodes);
    trees_.update(world_->trees);
    characters_.update_instances(input.first_person);
    auto const select = [this](scene::SceneLight &light) {
        light.enabled = lighting_mode_ == 0 ||
                        (lighting_mode_ <= 4 && light.parameters.type == lighting_mode_ - 1);
    };
    for (auto *light : lights_)
        select(*light);

    if (audio_rate_ != world_->time_rate) {
        audio_rate_ = world_->time_rate;
        audio_.set_time_rate(audio_rate_);
    }
    environment_.update(world_->time_of_day(), world_->simulation_seconds, position, *sun_, scene_);
    continent_view_.animate_wildlife(terrain_models_, position, delta_seconds,
                                     world_->time_of_day());
    particles_.begin_frame(delta_seconds);
    if (world_->water) {
        if (world_->water->raining)
            particles_.precipitation(position, *continent_, world_->water->snowing(position.y));
        particles_.rapids(world_->water->rapids, position);
        particles_.mist(world_->water->impacts, position);
        for (auto spring : world_->water->springs)
            particles_.spring(spring);
    }
    characters_.update_lights(particles_, lighting_mode_);
    auto const strength = environment_.torch_strength();
    for (auto &torch : wall_torches_) {
        torch.light->enabled = false;
        auto &state = torch.model->state;
        auto const distance = glm::distance(position, glm::vec3{state.world_transform[3]});
        state.visible = distance < 100.F && !world_->terrain.collapsed(torch.building);
        if (!state.visible || strength == 0) {
            torch.emitter.particles.clear();
            torch.emitter.burning = false;
            continue;
        }
        // A fixed flame needs far fewer particles than a swinging hand torch.
        auto &light = torch.light->parameters;
        light = particles_.emit_torch(torch.emitter, torch.building, state.world_transform, .035F);
        light.intensity *= strength;
        light.range = 16.F;
        select(*torch.light);
    }
    particles_.submit(scene_, environment_.definition().effects);
    return settled;
}

std::vector<WorldTextItem> WorldPresentation::world_labels(scene::FpsCamera const &camera,
                                                           Language language) const
{
    // Billboard labels stay at the bloom soft knee's zero-contribution boundary.
    // Printed panel lettering keeps the caller's colour.
    constexpr glm::vec3 label_color{1.F, 1.F, 1.F};
    std::vector<WorldTextItem> labels;

    for (auto const &label : continent_->labels())
        if (!world_->terrain.collapsed(label.building) &&
            (label.reading_distance == 0 ||
             glm::distance(world_->player(observer_).pose.position(), label.position) <=
                 label.reading_distance))
            labels.push_back({.text = dialogs(language).names().sign(label.text_id),
                              .center = label.position,
                              .line_height = label.line_height,
                              .color = label_color,
                              .normal = camera.position() - label.position});

    auto const local_id = world_->player(observer_).keyid;
    for (auto const &character : world_->characters) {
        if (!character.speech || character.keyid == local_id ||
            character.dialog_partner == local_id)
            continue;
        auto const center =
            character.pose.position() + glm::vec3{0, character.pose.body.height + 1.F, 0};
        labels.push_back({.text = dialogs(language).speech(*character.speech),
                          .center = center,
                          .line_height = 0.25F,
                          .color = label_color,
                          .normal = camera.position() - center});
    }

    return labels;
}

std::uint32_t WorldPresentation::object_capacity() const
{
    std::size_t const maximum = std::numeric_limits<std::uint32_t>::max();
    auto const count = scene_.draw_count() + continent_view_.grass_capacity_slack();
    if (count > maximum)
        throw Error("world draw capacity exceeds the supported range");
    return static_cast<std::uint32_t>(count);
}

GameLocation WorldPresentation::location(HudText const &text) const
{
    // Location follows the character even while the camera is panned elsewhere.
    glm::vec2 const position{world_->player(observer_).pose.position().x,
                             world_->player(observer_).pose.position().z};
    auto const *region = continent_->region_at(position);
    auto const *place = continent_->location_at(position);
    auto const *road = continent_->road_at(position);
    auto const localized = [&](std::string_view kind, auto const &entry) -> std::string_view {
        if (text.places.empty())
            return entry.name;
        auto const key =
            std::format("{}.{}.{}", continent_->identity().id, kind, std::to_underlying(entry.id));
        auto const it = text.places.find(key);
        if (it == text.places.end())
            return entry.name;
        return it->second;
    };
    return {.region = localized("region", *region),
            .place = place  ? localized("location", *place)
                     : road ? localized("road", *road)
                            : std::string_view{text.wilderness}};
}

float WorldPresentation::water_depth(glm::vec3 position) const
{
    auto const sample = continent_->geography({position.x, position.z});
    float const regional = std::clamp(sample.x + sample.y - position.y, 0.F, sample.y);
    return world_->water ? std::max(regional, world_->water->depth_at(position)) : regional;
}

bool WorldPresentation::update(float delta_seconds, WorldPresentationInput const &input)
{
    characters_.sync(scene_, resources_, items_);
    if (input.cycle_lighting)
        lighting_mode_ = (lighting_mode_ + 1) % std::tuple_size_v<decltype(HudText::lighting)>;
    output_.exposure =
        std::clamp(output_.exposure * std::exp2(static_cast<float>(input.exposure_steps) * 0.5F),
                   0.03125F, 16.0F);
    characters_.prepare_animation();
    scene_.update_animations(delta_seconds);
    characters_.finish_animation(delta_seconds);
    return update_scene(delta_seconds, input);
}

void WorldPresentation::update_listener(scene::FpsCamera const &camera)
{
    if (auto fog = scene_.fog(); fog && camera.position().y * 4.F > fog->end) {
        // At overview height even the closest terrain would disappear in distance fog.
        fog->end = camera.position().y * 4.F;
        scene_.set_fog(fog);
    }
    audio_.update(camera.position(), camera.forward(), camera.up());
}

void WorldPresentation::set_volume(float volume_percent)
{
    audio_.set_volume(volume_percent);
}

audio::AudioContext const &WorldPresentation::audio_context() const
{
    return audio_.context();
}

OutputSettings const &WorldPresentation::output() const
{
    return output_;
}

GpuFont const &WorldPresentation::font() const
{
    return font_;
}

double WorldPresentation::time_of_day() const
{
    return world_->time_of_day();
}

float WorldPresentation::time_rate() const
{
    return world_->time_rate;
}

int WorldPresentation::grass_density() const
{
    return grass_density_;
}

void WorldPresentation::set_grass_density(int density)
{
    grass_density_ = density;
    continent_view_.set_grass_density(density);
}

FogSettings &WorldPresentation::fog_settings()
{
    return environment_.fog_settings();
}

} // namespace lc1
