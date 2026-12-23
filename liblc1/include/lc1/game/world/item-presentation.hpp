#pragma once

#include "lc1/game/world/dropped-item.hpp"
#include "lc1/game/world/model-resources.hpp"
#include "lc1/scene/camera.hpp"
#include "lc1/scene/scene.hpp"
#include <tuple>

namespace lc1 {
struct WorldDefinitions;

struct CharacterPreview {
    scene::Scene scene;
    scene::FpsCamera camera;
};

CharacterPreview make_preview(std::vector<scene::Model> models, float zoom);
float helmet_scale(float fit_half_width);

class ItemPresentation {
  public:
    ItemPresentation(std::filesystem::path const &path, WorldDefinitions const &definitions,
                     ModelResources &resources);

    scene::Model const &model(std::uint32_t keyid) const { return item_models_.at(keyid).model; }

    glm::vec3 extent(std::uint32_t keyid) const { return item_models_.at(keyid).extent; }

    CharacterPreview preview(std::uint32_t resource, float yaw, float zoom) const;
    void update(scene::Scene &scene, glm::vec3 observer, std::span<DroppedItem const> items);

  private:
    struct ItemModel {
        scene::Model model;
        glm::mat4 ground_transform;
        float preview_yaw;
        glm::vec3 extent;
    };

    using DropLocation = std::tuple<std::array<float, 3>, std::uint32_t, float>;

    std::map<std::uint32_t, ItemModel> item_models_;
    std::map<DropLocation, scene::Model *> dropped_models_;
};
} // namespace lc1
