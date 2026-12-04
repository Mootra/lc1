#include "lc1/scene/model.hpp"
#include "lc1/error.hpp"

namespace lc1::scene {
ModelDefinition const &Model::definition(GpuModel const *asset)
{
    if (!asset)
        throw Error("scene model requires a GPU model");
    return asset->definition();
}

glm::mat4 Model::node_world_matrix(std::size_t node) const
{
    return state.node_world_matrix(node);
}

} // namespace lc1::scene
