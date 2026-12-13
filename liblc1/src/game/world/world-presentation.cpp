#include "lc1/game/world/world-presentation.hpp"
#include "lc1/game/debug/world-setup.hpp"
#include "lc1/game/dialog/dialog.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/image.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "lc1/text/utf8.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <spdlog/spdlog.h>

namespace lc1 {
namespace {
constexpr std::array lighting_names{"All",  "Directional", "Point",
                                    "Spot", "Sphere",      "Emission Only"};

// One font per frame, and its atlas is fixed once constructed: the face has to cover every
// script save data can hold, because the atlas requests only the codepoints that will be
// drawn. `runtime/assets/` is versioned via Git LFS; see
// docs/text-rendering.md.
constexpr std::string_view font_file = "fonts/SourceHanSansCN-Regular.otf";

// Include every possible dialog branch before the fixed atlas is uploaded.
std::u32string font_codepoints(WorldSnapshot const &world, DialogCatalog const &dialogs)
{
    std::u32string codepoints = text::ascii_codepoints();
    codepoints.append(dialogs.codepoints());
    auto const append = [&codepoints](std::string_view name) {
        codepoints.append(text::decode_utf8(name));
    };
    for (auto const &character : world.characters) {
        append(character.name);
        append(character.faction);
    }
    return codepoints;
}

} // namespace

WorldPresentation::WorldPresentation(Device const &device, std::filesystem::path const &asset_root,
                                     std::filesystem::path const &presentation_root,
                                     Continent const &continent, WorldSnapshot const &world,
                                     OutputSettings output, PlayerId observer,
                                     DialogCatalog const &dialogs)
    : world_(&world), continent_(&continent), observer_(observer),
      font_{device, text::GlyphAtlas{asset_root / font_file,
                                     {.codepoints = font_codepoints(world, dialogs)}}},
      white_{device, Image::load_from_file(asset_root / "textures/prototype-white.png"),
             TextureColorSpace::Srgb},
      continent_view_{device, white_, continent},
      showcase_{device, continent.spawn() + demo::showcase_offset(continent.identity())},
      environment_(EnvironmentDefinition::load(presentation_root / "maps.yaml", continent)),
      particles_(ParticleEffects::load(presentation_root / "effects.yaml")),
      resources_(device, asset_root),
      items_(presentation_root / "items.yaml", *world.definitions, resources_),
      characters_(world, observer), output_(output), audio_(environment_.definition(), asset_root)
{
    for (auto const &tree : world.trees) {
        TreeModels models{};
        constexpr std::array paths{"oak.glb",         "oak-cut-01.glb",   "oak-cut-02.glb",
                                   "oak-cut-03.glb",  "oak-felling.glb",  "oak-pruned.glb",
                                   "oak-stump.glb",   "oak-pruned-0.glb", "oak-pruned-1.glb",
                                   "oak-pruned-2.glb"};
        for (std::size_t i = 0; i < paths.size(); ++i) {
            ModelConfig config;
            config.path = std::string{"models/vegetation/oak/"} + paths[i];

            models.stages[i] = scene_.add_model(resources_.instantiate(config, {}));
            models.stages[i]->state.world_transform = glm::translate(glm::mat4{1}, tree.position());
            models.stages[i]->state.visible = false;
        }
        for (auto &log : models.logs) {
            log = scene_.add_model(items_.model(game::wood.keyid));
            log->state.visible = false;
        }
        auto const &definition = models.stages[4]->state.definition();
        auto const animation = definition.find_animation("Fell");
        auto const pivot = definition.find_node("Fall pivot");
        if (!animation || !pivot)
            throw Error("oak felling asset requires Fell animation and Fall pivot");
        models.fall_animation = *animation;
        models.fall_pivot = *pivot;
        tree_models_.emplace(tree.keyid, models);
    }
    for (auto const &node : world.ore_nodes) {
        std::array<scene::Model *, 4> models{};
        for (auto &model : models) {
            model = scene_.add_model(items_.model(game::pig_iron.keyid));
            model->state.visible = false;
        }
        ore_models_.emplace(node.keyid, models);
    }
    output_.bloom_strength = 0.12F;

    characters_.sync(scene_, resources_, items_);
    sun_ = scene_.add_light(to_light(scene::DirectionalLight{}));
    lights_.push_back(sun_);
    for (auto const &light : environment_.definition().lights)
        lights_.push_back(scene_.add_light(light));
    for (auto const &light : showcase_.lights())
        lights_.push_back(scene_.add_light(light));

    auto const add_draw = [this](scene::Model const &draw) { return scene_.add_model(draw); };
    std::vector<scene::Model *> terrain_models;
    for (auto const &draw : continent_view_.draw_items())
        terrain_models.push_back(add_draw(draw));
    for (auto const &batch : continent_view_.grass_batches())
        grass_models_.emplace_back(terrain_models[batch.draw_index], batch.level);
    for (auto const &draw : showcase_.draws())
        showcase_models_.push_back(add_draw(draw));

    update_scene(0, false);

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

void WorldPresentation::update_scene(float delta_seconds, bool first_person)
{
    auto const position = world_->player(observer_).pose.position();
    items_.update(scene_, position, world_->dropped_items);
    for (auto const &node : world_->ore_nodes) {
        auto const &models = ore_models_.at(node.keyid);
        models[0]->state.visible = true;
        // Authored pig-iron mesh bounds in metres; its base is at y=0.
        constexpr glm::vec3 extent{0.1425F, 0.037958022F, 0.069F};
        models[0]->state.world_transform =
            glm::scale(glm::translate(glm::mat4{1}, node.position()), node.size() / extent);
        for (unsigned i = 0; i < 3; ++i) {
            models[i + 1]->state.visible = node.instance.drops[i];
            models[i + 1]->state.world_transform =
                glm::scale(glm::translate(glm::mat4{1}, node.drop_position(i)), glm::vec3{3.0F});
        }
    }
    for (auto const &tree : world_->trees) {
        auto const &models = tree_models_.at(tree.keyid);
        auto const stage = tree.instance.pruned.value() ? 6U
                           : tree.instance.cuts == tree.definition.cuts_required
                               ? 4U
                               : std::min(3U, tree.instance.cuts);
        for (std::size_t i = 0; i < models.stages.size(); ++i)
            models.stages[i]->state.visible =
                i >= 7 ? tree.instance.pruned.value() &&
                             !tree.section_detached(static_cast<unsigned>(i - 7))
                       : i == stage;
        for (unsigned i = 0; i < 3; ++i) {
            models.logs[i]->state.visible =
                tree.section_detached(i) && !tree.instance.collected.value()[i];
            models.logs[i]->state.world_transform = glm::scale(
                glm::translate(glm::mat4{1}, tree.section_position(i)),
                glm::vec3{2.16F / 0.336022F, 2 * tree.definition.trunk_radius / 0.123328F,
                          2 * tree.definition.trunk_radius / 0.121908F});
        }
        for (std::size_t i = 4; i < models.stages.size(); ++i) {
            if (!models.stages[i]->state.visible)
                continue;
            auto &pose = models.stages[i]->state;
            pose.play_animation(models.fall_animation, false);
            pose.update_animation(tree.instance.fall_time);
            auto transform = pose.local_transforms()[models.fall_pivot];
            auto const &offset = tree.instance.log_offset;
            transform.translation += glm::vec3{offset[0], offset[1], offset[2]};
            pose.set_local_transform(models.fall_pivot, transform);
        }
    }

    auto const showcase = showcase_.draws();
    for (std::size_t i = 0; i < showcase.size(); ++i)
        showcase_models_[i]->state.world_transform = showcase[i].state.world_transform;

    characters_.update_instances(first_person);
    auto const select = [this](scene::SceneLight &light) {
        light.enabled = lighting_mode_ == 0 ||
                        (lighting_mode_ <= 4 && light.parameters.type == lighting_mode_ - 1);
    };
    for (auto *light : lights_)
        select(*light);

    environment_.update(delta_seconds, position, *sun_, scene_);
    particles_.begin_frame(delta_seconds);
    characters_.update_lights(particles_, lighting_mode_);
    particles_.submit(scene_, environment_.definition().effects);
}

std::vector<WorldTextItem> WorldPresentation::world_labels(scene::FpsCamera const &camera) const
{
    // Billboard labels stay at the bloom soft knee's zero-contribution boundary.
    // Printed panel lettering keeps the caller's colour.
    constexpr glm::vec3 label_color{1.F, 1.F, 1.F};
    std::vector<WorldTextItem> labels;
    labels.append_range(showcase_.labels());

    if (continent_->identity().id == "present") {
        glm::vec3 const center{27.0F, 3.4F, 34.0F};
        labels.push_back({.text = "Patrol House",
                          .center = center,
                          .line_height = 0.5F,
                          .color = label_color,
                          .normal = camera.position() - center});
    }

    for (auto const &character : world_->characters) {
        auto const center =
            character.pose.position() + glm::vec3{0, character.pose.body.height + 0.5F, 0};
        labels.push_back({.text = std::format("{} from {}", character.name, character.faction),
                          .center = center,
                          .line_height = 0.3F,
                          .color = label_color,
                          .normal = camera.position() - center});
        if (!character.speech.empty() && character.keyid != world_->player(observer_).keyid &&
            character.dialog_partner != world_->player(observer_).keyid) {
            auto const speech_center = center + glm::vec3{0, 0.5F, 0};
            labels.push_back({.text = character.speech,
                              .center = speech_center,
                              .line_height = 0.25F,
                              .color = label_color,
                              .normal = camera.position() - speech_center});
        }
    }

    return labels;
}

std::uint32_t WorldPresentation::object_capacity() const
{
    std::size_t const maximum = std::numeric_limits<std::uint32_t>::max();
    auto const count = scene_.draw_count();
    if (count > maximum)
        throw Error("world draw capacity exceeds the supported range");
    return static_cast<std::uint32_t>(count);
}

GameLocation WorldPresentation::location() const
{
    // Location follows the character even while the camera is panned elsewhere.
    glm::vec2 const position{world_->player(observer_).pose.position().x,
                             world_->player(observer_).pose.position().z};
    auto const *region = continent_->region_at(position);
    auto const *place = continent_->location_at(position);
    auto const *road = continent_->road_at(position);
    auto const local = world_->player(observer_).pose.position() - continent_->spawn() -
                       demo::showcase_offset(continent_->identity());
    bool const in_showcase = std::abs(local.x) < 24 && std::abs(local.z) < 23;
    return {.region = region->name,
            .place = in_showcase ? "Material Showcase"
                     : place     ? std::string_view{place->name}
                     : road      ? std::string_view{road->name}
                                 : "Wilderness"};
}

std::string_view WorldPresentation::lighting_name() const
{
    return lighting_names[lighting_mode_];
}

void WorldPresentation::update(float delta_seconds, WorldPresentationInput const &input)
{
    characters_.sync(scene_, resources_, items_);
    if (input.cycle_lighting)
        lighting_mode_ = (lighting_mode_ + 1) % lighting_names.size();
    if (input.toggle_showcase_motion)
        showcase_animated_ = !showcase_animated_;
    output_.exposure =
        std::clamp(output_.exposure * std::exp2(static_cast<float>(input.exposure_steps) * 0.5F),
                   0.03125F, 16.0F);
    if (showcase_animated_)
        showcase_time_ += delta_seconds;
    showcase_.update(showcase_time_);

    characters_.prepare_animation();
    scene_.update_animations(delta_seconds);
    characters_.finish_animation(delta_seconds);
    update_scene(delta_seconds, input.first_person);
}

void WorldPresentation::update_listener(scene::FpsCamera const &camera)
{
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

bool WorldPresentation::showcase_animated() const
{
    return showcase_animated_;
}

double WorldPresentation::time_of_day() const
{
    return environment_.time_of_day();
}

float WorldPresentation::time_rate() const
{
    return environment_.time_rate();
}

void WorldPresentation::set_time_rate(float rate)
{
    environment_.set_time_rate(rate);
}

int WorldPresentation::grass_density() const
{
    return grass_density_;
}

void WorldPresentation::set_grass_density(int density)
{
    grass_density_ = density;
    for (auto const &[model, level] : grass_models_)
        model->state.visible = level <= density;
}

FogSettings &WorldPresentation::fog_settings()
{
    return environment_.fog_settings();
}

} // namespace lc1
