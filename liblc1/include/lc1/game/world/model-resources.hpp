#pragma once

#include "lc1/game/character/character-body.hpp"
#include "lc1/game/character/model-config.hpp"
#include "lc1/scene/model.hpp"
#include <future>
#include <map>
#include <memory>
#include <span>

namespace lc1 {
struct CharacterSnapshot;

std::array<glm::vec3, 2> model_bounds(scene::Model const &model);

// Device outlives the cache. All returned models borrow assets until session teardown.
class ModelResources {
  public:
    ModelResources(Device const &device, std::filesystem::path const &asset_root,
                   std::span<CharacterSnapshot const> characters);

    scene::Model instantiate(ModelAssetConfig const &config, CharacterBody const &body);

    auto const &asset_root() const { return asset_root_; }

    std::size_t size() const { return model_resources_.size(); }

  private:
    Device const *device_;
    std::filesystem::path asset_root_;

    struct Import {
        ModelAssetConfig config;
        CharacterBody body;
        std::future<scene::ModelDefinition::Source> source;
    };

    std::vector<Import> imports_;
    void start_imports();

    struct Asset {
        ModelAssetConfig config;
        CharacterBody body;
        scene::GpuModel model;
        MaterialInfo material;

        Asset(Device const &device, scene::ModelDefinition::Source source,
              ModelAssetConfig const &config, CharacterBody const &body,
              MaterialInfo const &material);
    };

    std::map<std::pair<std::filesystem::path, TextureColorSpace>, std::unique_ptr<GpuTexture>>
        model_textures_;
    std::vector<std::unique_ptr<Asset>> model_resources_;
};
} // namespace lc1
