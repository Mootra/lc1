#include "lc1/game/world/model-resources.hpp"
#include "lc1/image.hpp"
#include "lc1/utf8-path.hpp"
#include <algorithm>
#include <chrono>
#include <spdlog/spdlog.h>

namespace lc1 {
ModelResources::Asset::Asset(Device const &device, std::filesystem::path const &asset_root,
                             ModelConfig const &config, CharacterBody const &body,
                             MaterialInfo const &material)
    : config(config), body(body),
      model(device, load_configured_model(config, asset_root, body), material), material(material)
{
}

scene::Model ModelResources::instantiate(ModelConfig const &config, CharacterBody const &body)
{
    auto const &asset_root = asset_root_;
    auto const &device = *device_;
    auto const instantiate_asset = [](Asset const &asset) {
        return scene::Model{.asset = &asset.model,
                            .material =
                                asset.model.has_embedded_materials() ? nullptr : &asset.material};
    };
    auto const found = std::ranges::find_if(model_resources_, [&](auto const &entry) {
        return entry->config == config &&
               (!config.path.value().empty() ||
                (entry->body.half_width == body.half_width && entry->body.height == body.height &&
                 entry->body.eye_height == body.eye_height));
    });
    if (found != model_resources_.end())
        return instantiate_asset(**found);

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
    model_resources_.push_back(std::make_unique<Asset>(device, asset_root, config, body, material));
    spdlog::debug("[model] ready path={} meshes={} elapsed_ms={}",
                  config.path.value().empty() ? "<procedural>" : config.path.value(),
                  model_resources_.back()->model.meshes().size(),
                  std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - started)
                      .count());
    return instantiate_asset(*model_resources_.back());
}
} // namespace lc1
