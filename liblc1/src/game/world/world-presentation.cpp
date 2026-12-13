#include "lc1/game/world/world-presentation.hpp"
#include "lc1/game/character/character-model.hpp"
#include "lc1/game/continent/village.hpp"
#include "lc1/game/debug/world-setup.hpp"
#include "lc1/game/dialog/dialog.hpp"
#include "lc1/game/party/party.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "lc1/image.hpp"
#include "lc1/scene/lights/directional-light.hpp"
#include "lc1/scene/lights/sphere-light.hpp"
#include "lc1/scene/lights/spot-light.hpp"
#include "lc1/scene/model-definition.hpp"
#include "lc1/text/utf8.hpp"
#include "lc1/utf8-path.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <glm/gtx/quaternion.hpp>
#include <limits>
#include <numbers>
#include <set>
#include <spdlog/spdlog.h>

namespace lc1 {
namespace {
constexpr float daylight_intensity = 1.2F;
constexpr float overcast_daylight_intensity = 0.6F;

float helmet_scale(float fit_half_width)
{
    return fit_half_width / CharacterBody{}.half_width;
}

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

std::array<glm::vec3, 2> model_bounds(scene::Model const &model)
{
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};
    for (auto const &instance : model.state.mesh_placements()) {
        auto const &bounds = model.asset->meshes()[instance.mesh].bounds();
        for (int corner = 0; corner < 8; ++corner) {
            glm::vec3 const point{bounds[(corner & 1) != 0].x, bounds[(corner & 2) != 0].y,
                                  bounds[(corner & 4) != 0].z};
            auto const world = glm::vec3{instance.model_matrix * glm::vec4{point, 1}};
            low = glm::min(low, world);
            high = glm::max(high, world);
        }
    }
    return {low, high};
}

CharacterPreview make_preview(std::vector<scene::Model> models, float zoom)
{
    CharacterPreview result;
    auto &preview = result.scene;
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};
    preview.set_sky(scene::Sky{.color = {0, 0, 0}});
    preview.add_light({.direction = glm::normalize(glm::vec3{0.5F, -0.6F, 1}),
                       .color = {1, 0.9F, 0.76F},
                       .intensity = 3});
    preview.add_light({.direction = glm::normalize(glm::vec3{-1, -0.2F, -0.5F}),
                       .color = {0.6F, 0.75F, 1},
                       .intensity = 1.5F});
    for (auto &model : models) {
        model.state.view_visible = true;
        model.state.use_view_indices = false;
        model.state.view_hidden_nodes.clear();
        auto const bounds = model_bounds(model);
        low = glm::min(low, bounds[0]);
        high = glm::max(high, bounds[1]);
        preview.add_model(std::move(model));
    }
    auto const center = (low + high) * 0.5F;
    auto const half = (high - low) * 0.5F;
    constexpr float aspect = 512.0F / 768.0F;
    constexpr float half_fov = glm::radians(45.0F * 0.5F);
    float const distance =
        (std::max(half.y, half.x / aspect) / std::tan(half_fov) + half.z) * 1.12F / zoom;
    result.camera.set_aspect_ratio(aspect);
    result.camera.set_fov_y(45.0F);
    result.camera.set_position(center + glm::vec3{0, 0, -distance});
    result.camera.look_at(center);
    return result;
}

} // namespace

WorldPresentation::ModelResources::ModelResources(Device const &device,
                                                  std::filesystem::path const &asset_root,
                                                  ModelConfig const &config,
                                                  CharacterBody const &body,
                                                  MaterialInfo const &material)
    : config(config), body(body),
      model(device, load_configured_model(config, asset_root, body), material), material(material)
{
}

WorldPresentation::ModelResources &
WorldPresentation::resources_for(Device const &device, std::filesystem::path const &asset_root,
                                 ModelConfig const &config, CharacterBody const &body)
{
    auto const found = std::ranges::find_if(model_resources_, [&](auto const &entry) {
        return entry->config == config &&
               (!config.path.value().empty() ||
                (entry->body.half_width == body.half_width && entry->body.height == body.height &&
                 entry->body.eye_height == body.eye_height));
    });
    if (found != model_resources_.end())
        return **found;

    auto const started = std::chrono::steady_clock::now();
    spdlog::debug("[model] loading asset_root={} path={} body_height={}", asset_root.string(),
                  config.path.value().empty() ? "<procedural>" : config.path.value(), body.height);
    auto const &configured = config.material.value();
    auto material = configured.material();
    auto const load_texture = [&](std::string const &path,
                                  TextureColorSpace space) -> MaterialTexture {
        if (path.empty())
            return {};
        auto const key = std::pair{path_from_utf8(path).lexically_normal(), space};
        auto found = model_textures_.find(key);
        if (found == model_textures_.end())
            found =
                model_textures_
                    .emplace(key, std::make_unique<GpuTexture>(
                                      device, Image::load_from_file(asset_root / key.first), space))
                    .first;
        return {.texture = found->second.get()};
    };
    material.base_color =
        load_texture(configured.base_color_texture.value(), TextureColorSpace::Srgb);
    material.metallic_roughness =
        load_texture(configured.metallic_roughness_texture.value(), TextureColorSpace::Linear);
    material.normal = load_texture(configured.normal_texture.value(), TextureColorSpace::Linear);
    material.emissive = load_texture(configured.emissive_texture.value(), TextureColorSpace::Srgb);
    model_resources_.push_back(
        std::make_unique<ModelResources>(device, asset_root, config, body, material));
    spdlog::debug("[model] ready path={} meshes={} elapsed_ms={}",
                  config.path.value().empty() ? "<procedural>" : config.path.value(),
                  model_resources_.back()->model.meshes().size(),
                  std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - started)
                      .count());
    return *model_resources_.back();
}

WorldPresentation::WorldPresentation(Device const &device, std::filesystem::path const &asset_root,
                                     Continent const &continent, WorldSnapshot const &world,
                                     OutputSettings output, PlayerId observer,
                                     DialogCatalog const &dialogs)
    : world_(&world), continent_(&continent), observer_(observer), device_(&device),
      asset_root_(asset_root),
      font_{device, text::GlyphAtlas{asset_root / font_file,
                                     {.codepoints = font_codepoints(world, dialogs)}}},
      white_{device, Image::load_from_file(asset_root / "textures/prototype-white.png"),
             TextureColorSpace::Srgb},
      continent_view_{device, white_, continent},
      showcase_{device, continent.spawn() + demo::showcase_offset(continent.identity())},
      output_(output), audio_(continent, asset_root)
{
    fog_settings_.enabled = continent.location(village::smithy) != nullptr;
    for (auto const *resource : game::resources) {
        auto const id = resource->keyid;
        ModelConfig config;
        if (auto found = world.definitions->weapons.find(id);
            found != world.definitions->weapons.end())
            config = found->second.model_config();
        if (config.path.value().empty()) {
            if (id == game::moneta.keyid)
                config.path = "models/inventory/moneta.glb";
            else if (id == game::wood.keyid)
                config.path = "models/inventory/wood.glb";
            else if (id == game::pig_iron.keyid)
                config.path = "models/inventory/pig-iron.glb";
            else if (id == game::iron_helmet.keyid)
                config.path = "models/equipment/iron-helmet.glb";
            else if (id == game::sword.keyid || id == game::sword_2.keyid ||
                     id == game::sword_3.keyid)
                config.path = "models/kingdom/KingdomLongsword.obj";
            else if (id == game::flashlight.keyid)
                config.path = "builtin:flashlight";
            else if (id == game::torch.keyid)
                config.path = "builtin:torch";
            else if (id == game::axe.keyid)
                config.path = "builtin:axe";
            else if (id == game::pickaxe.keyid)
                config.path = "builtin:pickaxe";
        }
        scene::GpuModel const *mesh;
        MaterialInfo const *material;
        if (config.path.value().empty()) {
            auto item = std::make_unique<PreviewItem>(device, make_inventory_model(id));
            item->material.parameters.metallic_factor = id == game::body_armor.keyid ? 0.8F : 0.0F;
            item->material.parameters.roughness_factor = 0.7F;
            mesh = &item->model;
            material = &item->material;
            procedural_items_.push_back(std::move(item));
        }
        else {
            auto const &item = resources_for(device, asset_root, config, {});
            mesh = &item.model;
            material = item.model.has_embedded_materials() ? nullptr : &item.material;
        }

        scene::Model model{.asset = mesh, .material = material};
        auto const unplaced = model_bounds(model);
        auto const size = unplaced[1] - unplaced[0];
        auto const scale = resource->category == game::ResourceCategory::Equipment
                               ? 1.0F
                               : std::min(2.5F, 0.45F / std::max({size.x, size.y, size.z}));
        if (size.y > std::max(size.x, size.z) && id != game::iron_helmet.keyid)
            model.state.world_transform =
                glm::rotate(glm::mat4{1}, glm::half_pi<float>(), glm::vec3{1, 0, 0});
        auto const bounds = model_bounds(model);
        auto const center = (bounds[0] + bounds[1]) * 0.5F;
        auto const ground =
            glm::translate(glm::mat4{1}, glm::vec3{-center.x, -bounds[0].y, -center.z} * scale) *
            glm::scale(model.state.world_transform, glm::vec3{scale});
        model.state.world_transform = glm::mat4{1};
        item_models_.emplace(id, ItemModel{std::move(model), ground});
    }
    for (auto const &tree : world.trees) {
        TreeModels models{};
        constexpr std::array paths{"oak.glb",         "oak-cut-01.glb",   "oak-cut-02.glb",
                                   "oak-cut-03.glb",  "oak-felling.glb",  "oak-pruned.glb",
                                   "oak-stump.glb",   "oak-pruned-0.glb", "oak-pruned-1.glb",
                                   "oak-pruned-2.glb"};
        for (std::size_t i = 0; i < paths.size(); ++i) {
            ModelConfig config;
            config.path = std::string{"models/vegetation/oak/"} + paths[i];
            auto &resources = resources_for(device, asset_root, config, {});
            models.stages[i] = scene_.add_model(
                {.asset = &resources.model,
                 .material =
                     resources.model.has_embedded_materials() ? nullptr : &resources.material});
            models.stages[i]->state.world_transform = glm::translate(glm::mat4{1}, tree.position());
            models.stages[i]->state.visible = false;
        }
        for (auto &log : models.logs) {
            ModelConfig config;
            config.path = "models/inventory/wood.glb";
            auto &resources = resources_for(device, asset_root, config, {});
            log = scene_.add_model({.asset = &resources.model,
                                    .material = resources.model.has_embedded_materials()
                                                    ? nullptr
                                                    : &resources.material});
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
        ModelConfig config;
        config.path = "models/inventory/pig-iron.glb";
        auto &resources = resources_for(device, asset_root, config, {});
        for (auto &model : models) {
            model = scene_.add_model({.asset = &resources.model,
                                      .material = resources.model.has_embedded_materials()
                                                      ? nullptr
                                                      : &resources.material});
            model->state.visible = false;
        }
        ore_models_.emplace(node.keyid, models);
    }
    output_.bloom_strength = 0.12F;
    sync_character_models();

    scene::DirectionalLight const sun{
        .base = {.color = glm::vec3{1.0F, 0.95F, 0.9F}, .intensity = daylight_intensity},
        .direction = glm::normalize(glm::vec3{-1.0F, -1.0F, -1.0F})};
    scene::SphereLight const lamp{.base = {.color = glm::vec3{1.0F, 0.5F, 0.5F}, .intensity = 128},
                                  .position = continent_->spawn() + glm::vec3{3.0F, 10.0F, 0.0F},
                                  .radius = 1.0F,
                                  .shadow_sample_count = 2};
    sun_ = scene_.add_light(to_light(sun));
    lights_.push_back(sun_);
    lights_.push_back(scene_.add_light(to_light(lamp)));
    if (continent_->location(village::smithy)) {
        lights_.push_back(scene_.add_light(
            to_light(scene::SphereLight{.base = {.color = {1.0F, 0.28F, 0.045F}, .intensity = 28},
                                        .position = village::hearth + glm::vec3{0, 0.35F, 0},
                                        .radius = 0.4F,
                                        .shadow_sample_count = 2})));
    }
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
    update_instances();
    update_lighting();
    update_particles(0);

    spdlog::info("[presentation] ready characters={} model_resources={} draws={}",
                 character_models_.size(), model_resources_.size(), scene_.draw_count());
}

void WorldPresentation::sync_character_models()
{
    if (std::ranges::equal(character_models_, world_->characters, {}, &CharacterModels::keyid,
                           &CharacterSnapshot::keyid))
        return;
    for (auto const &models : character_models_) {
        auto const found = std::ranges::lower_bound(world_->characters, models.keyid, {},
                                                    &CharacterSnapshot::keyid);
        if (found != world_->characters.end() && found->keyid == models.keyid)
            continue;
        for (auto const &[id, weapon] : models.weapons)
            scene_.remove_model(weapon.model);
        scene_.remove_model(models.character);
        scene_.remove_model(models.helmet);
        scene_.remove_light(models.hand_light);
    }

    std::vector<CharacterModels> next;
    next.reserve(world_->characters.size());
    auto existing = character_models_.begin();
    for (auto const &character : world_->characters) {
        while (existing != character_models_.end() && existing->keyid < character.keyid)
            ++existing;
        if (existing != character_models_.end() && existing->keyid == character.keyid) {
            next.push_back(std::move(*existing));
            continue;
        }
        auto const i = next.size();
        auto const &config = *character.model;
        auto &resources = resources_for(*device_, asset_root_, config, character.pose.body);
        scene::Model body{
            .asset = &resources.model,
            .material = resources.model.has_embedded_materials() ? nullptr : &resources.material};
        body.state.world_transform = character.pose.transform().model_matrix();
        body.state.view_hidden_nodes =
            first_person_hidden_nodes(config, resources.model.definition().nodes());
        auto *model = scene_.add_model(std::move(body));

        auto const find_animation = [&](std::string const &name) -> std::optional<std::size_t> {
            if (name.empty())
                return std::nullopt;
            auto const clip = resources.model.definition().find_animation(name);
            if (!clip)
                throw Error("character model is missing animation {}", name);
            return clip;
        };
        std::array<std::optional<std::size_t>, character_animation_count> animations{};
        for (std::size_t index = 0; index < animations.size(); ++index) {
            auto const name = config.animation_name(static_cast<CharacterAnimation>(index));
            if (name.empty())
                continue;
            auto const clip = resources.model.definition().find_animation(name);
            if (!clip)
                throw Error("character model is missing animation {}", name);
            animations[index] = clip;
        }
        auto const idle_animation = animations[static_cast<std::size_t>(CharacterAnimation::Idle)];
        auto const death_animation =
            animations[static_cast<std::size_t>(CharacterAnimation::Death)];
        if (auto const animation = character.timed_animation;
            animation && animations[static_cast<std::size_t>(animation->clip)]) {
            model->state.play_animation(*animations[static_cast<std::size_t>(animation->clip)],
                                        false);
            model->state.update_animation(animation->seconds);
        }
        else if (idle_animation) {
            model->state.play_animation(*idle_animation, true);
            auto const &clip = resources.model.definition().animations()[*idle_animation];
            model->state.update_animation(static_cast<float>(i % 11) * clip.duration() / 11.0F);
        }
        if (character.dead && !death_animation) {
            model->state.reset_pose();
        }
        else if (character.dead && !character.timed_animation) {
            model->state.play_animation(*death_animation, false);
            model->state.update_animation(character.reaction_time);
        }
        auto const mount = resources.model.definition().find_node(config.weapon_mount.value());
        std::optional<std::size_t> eyes_mount;
        if (!config.eyes.value().empty()) {
            eyes_mount = resources.model.definition().find_node(config.eyes.value());
            if (!eyes_mount)
                throw Error("character model is missing eyes mount {}", config.eyes.value());
        }
        std::map<std::uint32_t, WeaponModel> weapons;
        std::optional<WeaponModel> equipped;
        // Preload definition assets and retain hidden placements. Switching equipment
        // does not destroy resources borrowed by in-flight frames or grow frame capacity.
        for (auto const &[id, definition] : world_->definitions->weapons) {
            auto const &weapon_config = definition.model_config();
            if (weapon_config.path.value().empty())
                continue;
            auto &weapon_resources =
                resources_for(*device_, asset_root_, weapon_config, character.pose.body);
            auto *placement =
                scene_.add_model({.asset = &weapon_resources.model,
                                  .material = weapon_resources.model.has_embedded_materials()
                                                  ? nullptr
                                                  : &weapon_resources.material});
            placement->state.visible = false;
            auto const &name = weapon_config.action_animation.value();
            std::optional<std::size_t> animation;
            if (!name.empty()) {
                animation = weapon_resources.model.definition().find_animation(name);
                if (!animation)
                    throw Error("model is missing animation {}", name);
            }
            WeaponModel const weapon{placement, animation, definition.action()};
            weapons.emplace(id, weapon);
            if (character.main_hand == id) {
                placement->state.visible = true;
                equipped = weapon;
            }
        }
        auto helmet_model = item_models_.at(game::iron_helmet.keyid).model;
        helmet_model.state.visible = false;
        auto *helmet = scene_.add_model(std::move(helmet_model));
        auto *hand_light = scene_.add_light(
            to_light(scene::SpotLight{.base = {.color = {1.0F, 0.95F, 0.8F}, .intensity = 64},
                                      .position = character.pose.position(),
                                      .direction = character.pose.look_direction(),
                                      .inner_angle = glm::radians(15.0F),
                                      .outer_angle = glm::radians(30.0F)}));
        hand_light->enabled = character.flashlight_on;
        next.push_back({.keyid = character.keyid,
                        .character = model,
                        .weapon = equipped,
                        .mount = mount,
                        .attack_sequence = character.attack_sequence,
                        .nod_sequence = character.nod_sequence,
                        .hit_sequence = character.hit_sequence,
                        .dead = character.dead,
                        .weapons = std::move(weapons),
                        .hand_light = hand_light,
                        .particles = {},
                        .helmet = helmet,
                        .head_mount = resources.model.definition().find_node("Head"),
                        .eyes_mount = eyes_mount,
                        .eyes_offset = config.eyes_offset.value().transform().matrix(),
                        .animations = animations,
                        .crouch_animation = find_animation(*config.crouch_animation)});
        if (config.path.value() == "models/remiel-swimsuit/remiel.glb") {
            next.back().remiel_motion.emplace(model->state.definition());
            next.back().prone_animation = find_animation("Prone");
        }
    }
    character_models_ = std::move(next);
}

scene::Model const &WorldPresentation::character_model(std::uint32_t keyid) const
{
    auto const found = std::ranges::find(character_models_, keyid, &CharacterModels::keyid);
    if (found == character_models_.end())
        throw Error("unknown character model {}", keyid);
    return *found->character;
}

scene::Model const *WorldPresentation::weapon_model(std::uint32_t keyid) const
{
    auto const found = std::ranges::find(character_models_, keyid, &CharacterModels::keyid);
    if (found == character_models_.end())
        throw Error("unknown character model {}", keyid);
    return found->weapon ? found->weapon->model : nullptr;
}

scene::Scene const &WorldPresentation::scene() const
{
    return scene_;
}

std::optional<std::size_t> WorldPresentation::CharacterModels::locomotion(bool moving,
                                                                          bool running) const
{
    if (moving) {
        if (auto const sprint = animation(CharacterAnimation::Sprint); running && sprint)
            return sprint;
        if (auto const walk = animation(CharacterAnimation::Walk))
            return walk;
    }
    return animation(CharacterAnimation::Idle);
}

void WorldPresentation::update_dropped_items()
{
    auto const observer = world_->player(observer_).pose.position();
    std::set<DropLocation> visible;
    for (auto const &item : world_->dropped_items) {
        if (glm::distance(observer, item.point()) > 25.0F)
            continue;
        auto const scale =
            item.resource == game::iron_helmet.keyid
                ? helmet_scale(item.fit_half_width.value().value_or(CharacterBody{}.half_width))
                : 1.0F;
        visible.emplace(item.position, item.resource, scale);
    }

    for (auto entry = dropped_models_.begin(); entry != dropped_models_.end();) {
        if (visible.contains(entry->first))
            ++entry;
        else {
            scene_.remove_model(entry->second);
            entry = dropped_models_.erase(entry);
        }
    }
    std::optional<std::array<float, 3>> pile;
    unsigned index = 0;
    for (auto const &location : visible) {
        auto const &[position, resource, scale] = location;
        if (pile != position) {
            pile = position;
            index = 0;
        }
        auto const &asset = item_models_.at(resource);
        auto [entry, added] = dropped_models_.try_emplace(location, nullptr);
        if (added)
            entry->second = scene_.add_model(asset.model);
        glm::vec3 point{position[0], position[1], position[2]};
        // Different item types at one location share the pickup point without intersecting.
        if (index != 0) {
            auto const angle = static_cast<float>(index) * 2.4F;
            auto const radius = 0.24F * std::sqrt(static_cast<float>(index));
            point += glm::vec3{radius * std::cos(angle), 0, radius * std::sin(angle)};
        }
        entry->second->state.world_transform =
            glm::scale(glm::translate(glm::mat4{1}, point), glm::vec3{scale}) *
            asset.ground_transform;
        ++index;
    }
}

void WorldPresentation::update_instances()
{
    update_dropped_items();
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
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto const &state = world_->characters[i];
        auto &models = character_models_[i];
        auto const body = state.pose.transform().rigid_matrix();
        auto const reaction =
            (state.dead && models.animation(CharacterAnimation::Death)) ||
                    (!state.dead && models.animation(CharacterAnimation::HitReact))
                ? glm::mat4{1}
                : character_reaction_transform(state.dead, state.reaction_time, state.pose.body);
        models.character->state.world_transform =
            glm::scale(body, state.pose.transform().scale) * reaction *
            glm::scale(glm::mat4{1}, glm::vec3{state.proportions.scale});
        auto const observer = first_person_ && state.keyid == world_->player(observer_).keyid;
        models.character->state.use_view_indices = observer;
        models.helmet->state.view_visible = !observer;
        auto const head = state.equipment.find(EquipmentType::Head);
        models.helmet->state.visible =
            head != state.equipment.end() && head->second == game::iron_helmet.keyid;
        if (models.helmet->state.visible) {
            auto const scale = helmet_scale(state.pose.body.half_width);
            auto mount = body * reaction *
                         glm::translate(glm::mat4{1}, glm::vec3{0, state.pose.body.eye_height, 0});
            glm::vec3 offset{0, 0.025F, 0.08F};
            if (models.eyes_mount)
                mount =
                    models.character->node_world_matrix(*models.eyes_mount) * models.eyes_offset;
            else if (models.head_mount) {
                mount = models.character->node_world_matrix(*models.head_mount);
                offset = {0, 0.08F, 0};
            }
            // The asset's visor faces +Z. The character/camera forward axis is -Z.
            auto const rigid_mount =
                glm::mat4{glm::vec4{glm::normalize(glm::vec3{mount[0]}), 0},
                          glm::vec4{glm::normalize(glm::vec3{mount[1]}), 0},
                          glm::vec4{glm::normalize(glm::vec3{mount[2]}), 0}, mount[3]};
            models.helmet->state.world_transform =
                glm::scale(glm::rotate(glm::translate(rigid_mount, offset * scale),
                                       glm::pi<float>(), glm::vec3{0, 1, 0}),
                           glm::vec3{scale});
        }
        if (models.weapon) {
            auto hand = models.mount
                            ? glm::vec3{models.character->node_world_matrix(*models.mount)[3]}
                            : state.pose.position() +
                                  glm::vec3{0, state.pose.body.eye_height - 0.3F, 0} +
                                  state.pose.right() * 0.35F;
            glm::mat4 orientation;
            if (models.weapon->action == WeaponAction::ToggleLight)
                orientation = glm::mat4_cast(
                    glm::quatLookAt(state.pose.look_direction(), glm::vec3{0, 1, 0}));
            else if (models.mount && models.weapon->action != WeaponAction::Torch)
                orientation = glm::mat4{glm::mat3{body} * glm::mat3{reaction}} *
                              glm::mat4_cast(models.character->state.node_rotation(*models.mount));
            else
                orientation = glm::rotate(glm::mat4{1}, glm::radians(state.pose.body_yaw()),
                                          glm::vec3{0, 1, 0});
            if ((models.weapon->action == WeaponAction::MeleeAttack ||
                 models.weapon->action == WeaponAction::ChopTree ||
                 models.weapon->action == WeaponAction::MineOre) &&
                state.attack_progress < 1 &&
                (state.attack_direction != AttackDirection::Overhead ||
                 models.weapon->action == WeaponAction::ChopTree ||
                 models.weapon->action == WeaponAction::MineOre)) {
                // The configured weapon's resting blade points along local +Y.
                auto const phase = state.attack_phase;
                if (!models.mount && models.weapon->action == WeaponAction::ChopTree &&
                    state.attack_direction == AttackDirection::Overhead)
                    hand.y -= combat::axe_lowering(state.pose.body.height, phase);
                auto blade =
                    combat::blade_endpoint(state.attack_direction, std::clamp(phase, 0.0F, 1.0F));
                glm::vec3 const rest{0, 0.70710678F, -0.70710678F};
                if (phase < 0)
                    blade = glm::mix(rest, blade, phase + 1);
                else if (phase > 1)
                    blade = glm::mix(blade, rest, phase - 1);
                auto const yaw =
                    glm::angleAxis(glm::radians(state.pose.body_yaw()), glm::vec3{0, 1, 0});
                orientation =
                    glm::mat4_cast(yaw * glm::rotation(glm::vec3{0, 1, 0}, glm::normalize(blade)));
                models.weapon->model->state.reset_pose();
            }
            models.weapon->model->state.world_transform =
                glm::translate(glm::mat4{1}, hand) * orientation;
        }
    }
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

void WorldPresentation::update_lighting()
{
    auto const select = [this](scene::SceneLight &light) {
        light.enabled = lighting_mode_ == 0 ||
                        (lighting_mode_ <= 4 && light.parameters.type == lighting_mode_ - 1);
    };
    for (auto *light : lights_)
        select(*light);
    // At 06:00 the sun rises in +X, reaches its zenith at noon and sets at 18:00.
    auto const angle = (time_of_day_ - 6.0) * std::numbers::pi / 12.0;
    auto const altitude = static_cast<float>(std::sin(angle));
    sun_->parameters.direction = glm::vec3{-static_cast<float>(std::cos(angle)), -altitude, 0.0F};
    auto const position = world_->player(observer_).pose.position();
    float const village_weather =
        continent_->location(village::smithy)
            ? 1.0F - glm::smoothstep(
                         65.0F, 130.0F,
                         glm::distance(glm::vec2{position.x, position.z}, glm::vec2{0, 130}))
            : 0.0F;
    sun_->parameters.color =
        glm::mix(glm::vec3{1, 0.95F, 0.9F}, glm::vec3{0.7F, 0.8F, 1}, village_weather);
    sun_->parameters.intensity =
        glm::mix(daylight_intensity, overcast_daylight_intensity, village_weather) *
        std::max(altitude, 0.0F);
    sun_->enabled = sun_->enabled && altitude > 0.0F;
    // The visible sky follows the same sun the cloud layer is lit by: daylight blue
    // towards noon, a warm band while the sun crosses the horizon, and near-black at
    // night. A flat painted colour is what made the layer look pasted on.
    auto const rise = glm::smoothstep(0.0F, 0.28F, altitude);
    auto const twilight =
        glm::smoothstep(-0.10F, 0.05F, altitude) * (1.0F - glm::smoothstep(0.10F, 0.28F, altitude));
    glm::vec3 const daylight{0.22F, 0.34F, 0.55F};
    glm::vec3 const warm{0.60F, 0.30F, 0.15F};
    glm::vec3 const night_sky{0.010F, 0.014F, 0.030F};
    scene_.set_sky(scene::Sky{.color = night_sky + daylight * rise + warm * (0.55F * twilight)});
    scene_.set_fog(fog_settings_.enabled
                       ? std::optional{scene::DistanceFog{
                             .radiance = glm::vec3{0.24F, 0.28F, 0.31F} * std::max(altitude, 0.0F),
                             .start = fog_settings_.start,
                             .end = fog_settings_.end}}
                       : std::nullopt);
    scene_.set_diffuse_gi(scene::DiffuseGi{
        .center = world_->player(observer_).pose.position() + glm::vec3{0, 6, 0},
        .sky_radiance = sun_->enabled
                            ? glm::mix(glm::vec3{0.02F, 0.02625F, 0.035F},
                                       glm::vec3{0.01625F, 0.02F, 0.02625F}, village_weather) *
                                  altitude
                            : glm::vec3{0},
    });
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &models = character_models_[i];
        auto &light = *models.hand_light;
        auto const &state = world_->characters[i];
        bool const burning =
            models.weapon && models.weapon->action == WeaponAction::Torch && !state.dead;
        auto const phase = flame_time_ + static_cast<float>(models.keyid) * 1.73F;
        auto const flicker = std::sin(phase * 9.1F) * 0.07F + std::sin(phase * 15.7F) * 0.04F;
        glm::vec3 const tip =
            burning
                ? glm::vec3{models.weapon->model->state.world_transform * glm::vec4{0, 0.46F, 0, 1}}
                : glm::vec3{0};
        if (burning) {
            light.parameters = to_light(scene::SphereLight{
                .base = {.color = {1, 0.38F, 0.07F}, .intensity = 18.0F * (1.0F + flicker)},
                .position = tip + glm::vec3{0, 0.14F, 0},
                .radius = 0.08F,
                .shadow_sample_count = 2});
            light.enabled = lighting_mode_ == 0 || lighting_mode_ == 4;
            continue;
        }
        light.parameters =
            to_light(scene::SpotLight{.base = {.color = {1.0F, 0.95F, 0.8F}, .intensity = 64},
                                      .inner_angle = glm::radians(15.0F),
                                      .outer_angle = glm::radians(30.0F)});
        light.enabled = state.flashlight_on && models.weapon &&
                        models.weapon->action == WeaponAction::ToggleLight &&
                        (lighting_mode_ == 0 || lighting_mode_ == 3);
        if (light.enabled) {
            light.parameters.position =
                glm::vec3{models.weapon->model->state.world_transform * glm::vec4{0, 0, -0.25F, 1}};
            light.parameters.direction = glm::normalize(
                glm::vec3{models.weapon->model->state.world_transform * glm::vec4{0, 0, -1, 0}});
        }
    }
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
    sync_character_models();
    first_person_ = input.first_person;
    // One game hour per real minute at 1x: 24 minutes per day.
    time_of_day_ =
        std::fmod(time_of_day_ + static_cast<double>(delta_seconds) * time_rate_ / 60.0, 24.0);
    if (input.cycle_lighting)
        lighting_mode_ = (lighting_mode_ + 1) % lighting_names.size();
    if (input.toggle_showcase_motion)
        showcase_animated_ = !showcase_animated_;
    output_.exposure =
        std::clamp(output_.exposure * std::exp2(static_cast<float>(input.exposure_steps) * 0.5F),
                   0.03125F, 16.0F);
    if (showcase_animated_)
        showcase_time_ += delta_seconds;
    flame_time_ += delta_seconds;
    showcase_.update(showcase_time_);
    for (auto &models : character_models_) {
        for (auto const &[node, transform] : models.proportion_pose)
            models.character->state.set_local_transform(node, transform);
        models.proportion_pose.clear();
        if (models.remiel_motion)
            models.remiel_motion->restore(models.character->state);
    }
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &models = character_models_[i];
        auto const &state = world_->characters[i];
        auto const selected =
            state.main_hand ? models.weapons.find(*state.main_hand) : models.weapons.end();
        auto const equipped =
            selected == models.weapons.end() ? std::nullopt : std::optional{selected->second};
        if (models.weapon != equipped) {
            if (models.weapon)
                models.weapon->model->state.visible = false;
            models.weapon = equipped;
            if (equipped) {
                equipped->model->state.reset_pose();
                equipped->model->state.visible = true;
            }
            models.attack_sequence = state.attack_sequence;
        }
        if (state.timed_animation && models.animation(state.timed_animation->clip)) {
            if (models.weapon && (state.hit_sequence != models.hit_sequence ||
                                  state.attack_sequence != models.attack_sequence))
                models.weapon->model->state.reset_pose();
            models.hit_sequence = state.hit_sequence;
            models.attack_sequence = state.attack_sequence;
            continue;
        }
        if (state.dead || state.hit_sequence != models.hit_sequence) {
            if (state.dead && !models.dead) {
                if (auto const death = models.animation(CharacterAnimation::Death))
                    models.character->state.play_animation(*death, false);
                else
                    models.character->state.reset_pose();
            }
            if (!state.dead)
                if (auto const hit = models.animation(CharacterAnimation::HitReact))
                    models.character->state.play_animation(*hit, false);
            if (models.weapon && (state.hit_sequence != models.hit_sequence || !models.dead))
                models.weapon->model->state.reset_pose();
            models.dead = state.dead;
            models.hit_sequence = state.hit_sequence;
            models.nod_sequence = state.nod_sequence;
            models.attack_sequence = state.attack_sequence;
            continue;
        }
        auto const nod = state.nod_sequence;
        if (nod != models.nod_sequence) {
            if (auto const action = models.animation(CharacterAnimation::Action))
                models.character->state.play_animation(*action, false);
            models.nod_sequence = nod;
        }
        auto const body_attack = models.animation(CharacterAnimation::Attack);
        auto const sequence = state.attack_sequence;
        if (sequence != models.attack_sequence) {
            if (models.weapon && models.weapon->attack_animation)
                models.weapon->model->state.play_animation(*models.weapon->attack_animation, false);
            if (body_attack)
                models.character->state.play_animation(*body_attack, false);
            models.attack_sequence = sequence;
        }
        auto &pose = models.character->state;
        auto const playback = pose.playback();
        bool const action_playing =
            !state.timed_animation && playback && !playback->looping &&
            playback->animation != models.crouch_animation &&
            playback->animation != models.prone_animation &&
            (playback->animation != body_attack || state.attack_progress < 1) &&
            playback->time < pose.definition().animations()[playback->animation].duration();
        auto const locomotion = models.locomotion(state.moving, state.running);
        if (!action_playing) {
            if (locomotion &&
                (!playback || !playback->looping || playback->animation != *locomotion))
                pose.play_animation(*locomotion, true);
            else if (!locomotion && playback)
                pose.reset_pose();
        }
    }
    scene_.update_animations(delta_seconds);
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &models = character_models_[i];
        auto const &state = world_->characters[i];
        if (!state.dead && models.prone_animation && state.prone_amount > 0) {
            auto &pose = models.character->state;
            pose.play_animation(*models.prone_animation, false);
            pose.update_animation(
                state.prone_amount *
                pose.definition().animations()[*models.prone_animation].duration());
            continue;
        }
        if (!state.dead && models.crouch_animation && state.crouch_amount > 0) {
            auto &pose = models.character->state;
            pose.play_animation(*models.crouch_animation, false);
            pose.update_animation(
                state.crouch_amount *
                pose.definition().animations()[*models.crouch_animation].duration());
            continue;
        }
        bool sampled_timed_animation = false;
        if (auto const animation = state.timed_animation) {
            if (auto const index = models.animation(animation->clip)) {
                auto &pose = models.character->state;
                pose.play_animation(*index, false);
                pose.update_animation(animation->seconds);
                sampled_timed_animation = true;
            }
        }
        auto const body_attack = models.animation(CharacterAnimation::Attack);
        if (!sampled_timed_animation && !state.dead && body_attack && state.attack_progress < 1) {
            auto &pose = models.character->state;
            pose.play_animation(*body_attack, false);
            pose.update_animation(state.attack_progress *
                                  pose.definition().animations()[*body_attack].duration());
        }
        if (!state.dead && models.weapon && models.weapon->attack_animation &&
            state.attack_progress < 1) {
            auto &pose = models.weapon->model->state;
            pose.play_animation(*models.weapon->attack_animation, false);
            pose.update_animation(
                state.attack_progress *
                pose.definition().animations()[*models.weapon->attack_animation].duration());
        }
    }
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &models = character_models_[i];
        auto const &state = world_->characters[i];
        if (models.remiel_motion)
            models.remiel_motion->update(models.character->state,
                                         state.pose.transform().model_matrix(), delta_seconds,
                                         !state.moving && state.crouch_amount == 0 &&
                                             state.prone_amount == 0 && state.attack_progress >= 1,
                                         state.dead, state.pointing && state.prone_amount == 0,
                                         state.point_direction, state.prone_amount);
    }
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &models = character_models_[i];
        auto const scale = world_->characters[i].proportions.leg_height_scale;
        if (scale == 1)
            continue;
        auto &pose = models.character->state;
        for (auto const name : {"腰", "下半身"})
            if (auto node = pose.definition().find_node(name))
                models.proportion_pose.emplace_back(*node, pose.local_transforms()[*node]);
        apply_remiel_leg_height(pose, scale, world_->characters[i].prone_amount);
    }
    update_instances();
    update_lighting();
    update_particles(delta_seconds);
}

CharacterPreview WorldPresentation::character_preview(CharacterId id, float yaw, float zoom) const
{
    auto const found = std::ranges::find(character_models_, id.value, &CharacterModels::keyid);
    if (found == character_models_.end())
        throw Error("missing character preview {}", id.value);
    auto const normalization = glm::rotate(glm::mat4{1}, glm::radians(yaw), glm::vec3{0, 1, 0}) *
                               glm::inverse(world_->character(id).pose.transform().model_matrix());
    std::vector<scene::Model> models;
    for (auto const *source :
         {found->character, found->helmet, found->weapon ? found->weapon->model : nullptr}) {
        if (!source || !source->state.visible)
            continue;
        auto model = *source;
        model.state.world_transform = normalization * source->state.world_transform;
        models.push_back(std::move(model));
    }
    return make_preview(std::move(models), zoom);
}

CharacterPreview WorldPresentation::item_preview(std::uint32_t resource, float yaw,
                                                 float zoom) const
{
    auto const rotation = glm::rotate(glm::mat4{1}, glm::radians(yaw), glm::vec3{0, 1, 0}) *
                          glm::rotate(glm::mat4{1}, glm::radians(25.0F), glm::vec3{1, 0, 0});
    auto model = item_models_.at(resource).model;
    model.state.world_transform = rotation;
    if (resource == game::iron_helmet.keyid)
        model.state.world_transform = glm::rotate(rotation, glm::pi<float>(), glm::vec3{0, 1, 0});
    return make_preview({std::move(model)}, zoom);
}

void WorldPresentation::update_particles(float delta_seconds)
{
    std::vector<scene::Particle> visible;
    // Independent uniform samples keep position, speed and lifetime uncorrelated.
    auto const samples = [](std::uint32_t sequence, std::uint32_t seed) {
        glm::vec4 result;
        for (int axis = 0; axis < 4; ++axis) {
            auto hash = sequence * 747796405U + seed * 2891336453U +
                        static_cast<std::uint32_t>(axis) * 277803737U;
            hash = ((hash >> ((hash >> 28U) + 4U)) ^ hash) * 277803737U;
            hash = (hash >> 22U) ^ hash;
            result[axis] = static_cast<float>(hash & 0xffffffU) / 16777216.0F;
        }
        return result;
    };
    constexpr float emission_rate = 120000;
    for (std::size_t i = 0; i < character_models_.size(); ++i) {
        auto &emitter = character_models_[i];
        auto const &state = world_->characters[i];
        bool const burning =
            emitter.weapon && emitter.weapon->action == WeaponAction::Torch && !state.dead;
        if (!burning) {
            emitter.particles.clear();
            emitter.burning = false;
            emitter.emission = 0;
            continue;
        }
        auto const tip =
            glm::vec3{emitter.weapon->model->state.world_transform * glm::vec4{0, 0.46F, 0, 1}};
        if (!emitter.burning) {
            emitter.previous_tip = tip;
            emitter.emission = 0;
        }
        for (auto &particle : emitter.particles) {
            auto const acceleration = glm::vec3{0, particle.spark ? -0.6F : 0.7F, 0};
            particle.age += delta_seconds;
            particle.position += particle.velocity * delta_seconds +
                                 acceleration * (0.5F * delta_seconds * delta_seconds);
            particle.velocity += acceleration * delta_seconds;
        }
        std::erase_if(emitter.particles,
                      [](auto const &particle) { return particle.age >= particle.lifetime; });
        // Spawn only births still relevant after a long frame, rather than a stale backlog.
        auto const interval = std::min(delta_seconds, 1.0F);
        emitter.emission += interval * emission_rate;
        auto const count = static_cast<unsigned>(emitter.emission);
        emitter.emission -= static_cast<float>(count);
        for (unsigned birth = 0; birth < count; ++birth) {
            auto const sequence = ++emitter.particle_sequence;
            auto const random = samples(sequence, emitter.keyid);
            float const variation = random.z;
            float const angle = random.x * glm::two_pi<float>();
            bool const spark = random.w < 0.008F;
            float const lifetime = spark ? 0.056F + variation * 0.049F : 0.021F + random.w * 0.028F;
            float const age =
                (static_cast<float>(count - 1 - birth) + emitter.emission) / emission_rate;
            if (age >= lifetime)
                continue;
            float const radius = std::sqrt(random.y) * 0.055F;
            auto const offset = glm::vec3{std::cos(angle) * radius, 0, std::sin(angle) * radius};
            // The broad birth disk converges toward the plume axis as particles rise.
            auto const velocity =
                spark ? glm::vec3{std::cos(angle) * 0.25F, 12.6F + variation * 14.0F,
                                  std::sin(angle) * 0.25F}
                      : -offset / lifetime + glm::vec3{0, 6.3F + variation * 4.9F, 0};
            auto const fraction = delta_seconds > 0 ? age / delta_seconds : 0;
            auto const origin = glm::mix(tip, emitter.previous_tip, fraction) + offset;
            auto const acceleration = glm::vec3{0, spark ? -0.6F : 0.7F, 0};
            emitter.particles.push_back(
                {origin + velocity * age + acceleration * (0.5F * age * age),
                 velocity + acceleration * age, age, lifetime, variation, spark});
        }
        emitter.previous_tip = tip;
        emitter.burning = true;
        for (auto const &particle : emitter.particles) {
            float const life = particle.age / particle.lifetime;
            float const fade =
                glm::smoothstep(0.0F, 0.0025F, particle.age) * (1 - life) * (1 - life);
            auto const width = particle.spark
                                   ? 0.012F
                                   : (0.035F + particle.variation * 0.025F) * (1 - life * 0.65F);
            visible.push_back({
                .position =
                    particle.position +
                    (particle.spark
                         ? glm::vec3{0}
                         : glm::vec3{std::sin(particle.age * 17 + particle.variation * 23), 0,
                                     std::cos(particle.age * 13 + particle.variation * 31)} *
                               (0.035F * life * (1 - life))),
                .size = {width, particle.spark ? 0.04F : width},
                .radiance = particle.spark ? glm::vec3{8, 2.2F, 0.2F}
                                           : glm::mix(glm::vec3{12, 5.5F, 0.5F},
                                                      glm::vec3{4, 0.25F, 0.015F}, life),
                .opacity = particle.spark ? fade : fade * 0.85F,
                .rotation = particle.spark
                                ? particle.variation * 3
                                : std::sin(flame_time_ * 5 + particle.variation * 8) * 0.16F,
                .spark = particle.spark,
            });
        }
    }
    if (continent_->location(village::smithy)) {
        // Reconstruct live births on a fixed clock; each birth gets independent variation.
        constexpr float furnace_rate = 1800;
        auto const clock = flame_time_ * furnace_rate;
        auto const latest = static_cast<std::uint32_t>(std::floor(clock));
        for (std::uint32_t i = 0; i < 1800; ++i) {
            auto const random = samples(latest - i, 0xfaceU);
            float const age = (static_cast<float>(i) + glm::fract(clock)) / furnace_rate;
            float const lifetime = 0.315F + random.w * 0.385F;
            if (age >= lifetime)
                continue;
            float const life = age / lifetime;
            float const angle = random.x * glm::two_pi<float>();
            float const radius = std::sqrt(random.y) * (1 - life);
            float const sway = std::sin(age * 12 + random.z * 23) * life * (1 - life);
            float const width = (0.055F + random.z * 0.035F) * (1 - life * 0.7F);
            visible.push_back({
                .position = village::hearth +
                            glm::vec3{std::cos(angle) * radius * 0.5F + sway * 0.15F,
                                      age * (0.91F + random.z * 0.77F) + 0.35F * age * age,
                                      std::sin(angle) * radius * 0.65F + sway * 0.12F},
                .size = {width, width},
                .radiance = glm::mix(glm::vec3{12, 5.5F, 0.5F}, glm::vec3{4, 0.25F, 0.015F}, life),
                .opacity = glm::smoothstep(0.0F, 0.025F, age) * (1 - life) * (1 - life) * 0.85F,
                .spark = false,
            });
        }
    }
    if (continent_->location(village::smithy)) {
        // Sparse smoke shares the sorted transparent pass, with no emissive light.
        for (int i = 0; i < 10; ++i) {
            float const phase = glm::fract(flame_time_ * 0.12F + static_cast<float>(i) / 10);
            float const width = 0.55F + phase * 1.4F;
            visible.push_back({
                .position = village::chimney +
                            glm::vec3{phase * 3.5F, 0.3F + phase * 7, std::sin(phase * 5) * 0.35F},
                .size = {width, width * 1.4F},
                .radiance = {0.08F, 0.085F, 0.09F},
                .opacity = 0.14F * (1 - phase) * (1 - phase),
                .rotation = phase * 0.3F,
                .spark = false,
            });
        }
    }
    scene_.set_particles(std::move(visible));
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

glm::mat4 WorldPresentation::observer_eye_transform() const
{
    auto const &observer = world_->player(observer_);
    auto const models =
        std::ranges::find(character_models_, observer.keyid, &CharacterModels::keyid);
    if (models != character_models_.end() && models->eyes_mount)
        return models->character->node_world_matrix(*models->eyes_mount) * models->eyes_offset;
    auto transform = world_->player(observer_).pose.transform().model_matrix();
    transform[3] = glm::vec4{world_->player(observer_).pose.eye_position(), 1.0F};
    return transform;
}

} // namespace lc1

namespace lc1 {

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

} // namespace lc1

namespace lc1 {

double WorldPresentation::time_of_day() const
{
    return time_of_day_;
}

float WorldPresentation::time_rate() const
{
    return time_rate_;
}

void WorldPresentation::set_time_rate(float rate)
{
    time_rate_ = rate;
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
    return fog_settings_;
}

} // namespace lc1
