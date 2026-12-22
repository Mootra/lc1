#include "lc1/game/world/world-presentation.hpp"
#include "lc1/game/dialog/dialog.hpp"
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
std::u32string font_codepoints(WorldSnapshot const &world, DialogCatalog const &dialogs,
                               Continent const &continent)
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
    for (auto const &label : continent.labels())
        append(label.text);
    return codepoints;
}

} // namespace

WorldPresentation::WorldPresentation(Device const &device, std::filesystem::path const &asset_root,
                                     std::filesystem::path const &presentation_root,
                                     Continent const &continent, WorldSnapshot const &world,
                                     OutputSettings output, PlayerId observer,
                                     DialogCatalog const &dialogs, bool debug_showcase)
    : world_(&world), continent_(&continent), observer_(observer),
      font_{device, text::GlyphAtlas{asset_root / font_file,
                                     {.codepoints = font_codepoints(world, dialogs, continent)}}},
      white_{device, Image::load_from_file(asset_root / "textures/prototype-white.png"),
             TextureColorSpace::Srgb},
      resources_(device, asset_root, world.characters),
      continent_view_{device, white_, continent, world.player(observer).pose.position()},
      environment_(EnvironmentDefinition::load(presentation_root / "maps.yaml", continent)),
      particles_(ParticleEffects::load(presentation_root / "effects.yaml")),
      items_(presentation_root / "items.yaml", *world.definitions, resources_),
      trees_(presentation_root / "trees.yaml", world.trees, scene_, resources_, items_),
      ore_(world.ore_nodes, scene_, items_), characters_(world, observer), output_(output),
      audio_(environment_.definition(), asset_root)
{
    output_.bloom_strength = 0.12F;

    characters_.sync(scene_, resources_, items_);
    sun_ = scene_.add_light(to_light(scene::DirectionalLight{}));
    lights_.push_back(sun_);
    for (auto const &light : environment_.definition().lights)
        lights_.push_back(scene_.add_light(light));

    for (auto const &draw : continent_view_.draw_items())
        terrain_models_.push_back(scene_.add_model(draw));

    if (debug_showcase)
        showcase_.emplace(device, continent).attach(scene_, lights_);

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
    continent_view_.stream(scene_, world_->terrain, terrain_models_, position);

    continent_view_.sync_water(scene_, world_->water, delta_seconds);
    items_.update(scene_, position, world_->dropped_items);
    ore_.update(world_->ore_nodes);
    trees_.update(world_->trees);
    characters_.update_instances(first_person);
    auto const select = [this](scene::SceneLight &light) {
        light.enabled = lighting_mode_ == 0 ||
                        (lighting_mode_ <= 4 && light.parameters.type == lighting_mode_ - 1);
    };
    for (auto *light : lights_)
        select(*light);

    environment_.update(delta_seconds, position, *sun_, scene_);
    continent_view_.animate_wildlife(terrain_models_, position, delta_seconds,
                                     environment_.time_of_day());
    particles_.begin_frame(delta_seconds);
    if (world_->water) {
        if (world_->water->raining)
            particles_.rain(position, *continent_);
        particles_.rapids(world_->water->rapids, position);
        for (auto spring : world_->water->springs)
            particles_.spring(spring);
    }
    characters_.update_lights(particles_, lighting_mode_);
    particles_.submit(scene_, environment_.definition().effects);
}

std::vector<WorldTextItem> WorldPresentation::world_labels(scene::FpsCamera const &camera) const
{
    // Billboard labels stay at the bloom soft knee's zero-contribution boundary.
    // Printed panel lettering keeps the caller's colour.
    constexpr glm::vec3 label_color{1.F, 1.F, 1.F};
    std::vector<WorldTextItem> labels;
    if (showcase_)
        labels.append_range(showcase_->labels());

    for (auto const &label : continent_->labels())
        if (!world_->terrain.collapsed(label.building) &&
            (label.reading_distance == 0 ||
             glm::distance(world_->player(observer_).pose.position(), label.position) <=
                 label.reading_distance))
            labels.push_back({.text = label.text,
                              .center = label.position,
                              .line_height = label.line_height,
                              .color = label_color,
                              .normal = camera.position() - label.position});

    auto const &local = world_->player(observer_);
    for (auto const &character : world_->characters) {
        // Avoid covering a crowded street with overlapping labels.
        float const distance = glm::distance(local.pose.position(), character.pose.position());
        if (distance > 12.F && character.speech.empty())
            continue;
        auto const center =
            character.pose.position() + glm::vec3{0, character.pose.body.height + 0.5F, 0};
        labels.push_back({.text = distance <= 4.F
                                      ? std::format("{} from {}", character.name, character.faction)
                                      : character.name,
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
    auto const count = scene_.draw_count() + continent_view_.grass_capacity_slack();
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
    auto const exhibit = showcase_ ? showcase_->place(position) : std::string_view{};
    return {.region = region->name,
            .place = !exhibit.empty() ? exhibit
                     : place          ? std::string_view{place->name}
                     : road           ? std::string_view{road->name}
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
    if (showcase_)
        showcase_->update(delta_seconds, input.toggle_showcase_motion);
    output_.exposure =
        std::clamp(output_.exposure * std::exp2(static_cast<float>(input.exposure_steps) * 0.5F),
                   0.03125F, 16.0F);
    characters_.prepare_animation();
    scene_.update_animations(delta_seconds);
    characters_.finish_animation(delta_seconds);
    update_scene(delta_seconds, input.first_person);
}

void WorldPresentation::update_listener(scene::FpsCamera const &camera)
{
    if (world_->water && world_->water->depth_at(camera.position()) > 0)
        scene_.set_fog(
            scene::DistanceFog{.radiance = {0.022F, 0.12F, 0.16F}, .start = 0, .end = 6});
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

std::optional<bool> WorldPresentation::showcase_animated() const
{
    if (!showcase_)
        return std::nullopt;
    return showcase_->animated();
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
    audio_.set_time_rate(rate);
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
