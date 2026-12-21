#pragma once

#include "lc1/game/character/character-body.hpp"
#include "lc1/game/character/model-config.hpp"
#include "lc1/scene/model.hpp"
#include <map>
#include <memory>

namespace lc1 {
// Device outlives the cache. All returned models borrow assets until session teardown.
class ModelResources {
  public:
    ModelResources(Device const &device, std::filesystem::path const &asset_root)
        : device_(&device), asset_root_(asset_root)
    {
    }

    scene::Model instantiate(ModelAssetConfig const &config, CharacterBody const &body);

    std::size_t size() const { return model_resources_.size(); }

  private:
    Device const *device_;
    std::filesystem::path asset_root_;

    struct Asset {
        ModelAssetConfig config;
        CharacterBody body;
        scene::GpuModel model;
        MaterialInfo material;

        Asset(Device const &device, std::filesystem::path const &asset_root,
              ModelAssetConfig const &config, CharacterBody const &body,
              MaterialInfo const &material);
    };

    std::map<std::pair<std::filesystem::path, TextureColorSpace>, std::unique_ptr<GpuTexture>>
        model_textures_;
    std::vector<std::unique_ptr<Asset>> model_resources_;
};
} // namespace lc1
