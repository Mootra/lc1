#pragma once

#include "lc1/vk/render/render-data.hpp"

#include "lc1/scene/gpu-model.hpp"
#include "lc1/scene/model-state.hpp"

namespace lc1::scene {

// GpuModel and any material override are borrows, alive and unmoved until removal.
struct Model {
    GpuModel const *asset = nullptr;
    MaterialInfo const *material = nullptr;
    ModelState state{definition(asset)};
    WaterPlacement water{};
    glm::mat4 node_world_matrix(std::size_t node) const;

  private:
    static ModelDefinition const &definition(GpuModel const *asset);
};

} // namespace lc1::scene
