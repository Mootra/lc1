#include "lc1/game/world/ore-presentation.hpp"
#include "lc1/game/resources/catalog.hpp"

namespace lc1 {
OrePresentation::OrePresentation(std::span<OreNode const> nodes, scene::Scene &scene,
                                 ItemPresentation const &items)
    : extent_(items.extent(game::pig_iron.keyid))
{
    auto const &model = items.model(game::pig_iron.keyid);
    for (auto const &node : nodes) {
        auto &instance = instances_[node.keyid];
        instance.vein = scene.add_model(model);
        for (auto &drop : instance.drops) {
            drop = scene.add_model(model);
            drop->state.world_transform = glm::scale(glm::mat4{1}, glm::vec3{3.0F});
        }
    }
}

void OrePresentation::update(std::span<OreNode const> nodes)
{
    for (auto const &node : nodes) {
        auto const &models = instances_.at(node.keyid);
        models.vein->state.world_transform =
            glm::scale(glm::translate(glm::mat4{1}, node.position()), node.size() / extent_);
        for (unsigned i = 0; i < models.drops.size(); ++i) {
            auto &drop = models.drops[i]->state;
            drop.visible = node.instance.drops[i];
            drop.world_transform[3] = glm::vec4{node.drop_position(i), 1};
        }
    }
}
} // namespace lc1
