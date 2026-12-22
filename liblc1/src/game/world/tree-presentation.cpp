#include "lc1/game/world/tree-presentation.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "presentation-yaml.hpp"
#include <algorithm>

namespace lc1 {
TreePresentation::TreePresentation(std::filesystem::path const &path, std::span<Tree const> trees,
                                   scene::Scene &scene, ModelResources &resources,
                                   ItemPresentation const &items)
    : scene_(&scene), resources_(&resources)
{
    if (trees.empty())
        return;
    config_ = read_presentation_yaml<TreeModels>(path);
    if (config_.standing.empty())
        throw Error("{}: no standing tree model", path.string());
    auto validate_path = [&](std::string const &name) {
        if (name.empty())
            throw Error("{}: empty tree model path", path.string());
    };
    for (auto const &name : config_.standing)
        validate_path(name);
    validate_path(config_.falling);
    validate_path(config_.stump);
    for (auto const &name : config_.sections)
        validate_path(name);
    for (auto const &tree : trees) {
        auto &instance = instances_[tree.keyid];
        auto const diameter = 2 * tree.definition.trunk_radius;
        auto const scale =
            glm::vec3{Tree::section_length, diameter, diameter} / items.extent(game::wood.keyid);
        for (auto &log : instance.logs) {
            log = scene.add_model(items.model(game::wood.keyid));
            log->state.world_transform = glm::scale(glm::mat4{1}, scale);
        }
    }
}

void TreePresentation::update(std::span<Tree const> trees)
{
    for (auto const &tree : trees) {
        auto &models = instances_.at(tree.keyid);
        bool const pruned = tree.instance.pruned.value();
        bool const cut = tree.instance.cuts == tree.definition.cuts_required;
        auto const stage = std::min<std::size_t>(tree.instance.cuts, config_.standing.size() - 1);
        auto show = [&](Part &part, std::string const &path, bool animated) {
            if (part.path != &path) {
                ModelAssetConfig asset;
                asset.path = path;
                auto model = resources_->instantiate(asset, {});
                model.state.world_transform = glm::translate(glm::mat4{1}, tree.position());
                if (animated) {
                    auto const &definition = model.state.definition();
                    auto const animation = definition.find_animation(config_.animation);
                    auto const pivot = definition.find_node(config_.pivot);
                    if (!animation || !pivot)
                        throw Error("{} requires animation '{}' and node '{}'", path,
                                    config_.animation, config_.pivot);
                    part.animation = *animation;
                    part.pivot = *pivot;
                }
                auto *next = scene_->add_model(std::move(model));
                if (part.model)
                    scene_->remove_model(part.model);
                part.model = next;
                part.path = &path;
            }
            auto &pose = part.model->state;
            pose.visible = true;
            if (!animated)
                return;
            pose.play_animation(part.animation, false);
            pose.update_animation(tree.instance.fall_time);
            auto transform = pose.local_transforms()[part.pivot];
            auto const &offset = tree.instance.log_offset;
            transform.translation += glm::vec3{offset[0], offset[1], offset[2]};
            pose.set_local_transform(part.pivot, transform);
        };
        show(models.trunk,
             pruned ? config_.stump
             : cut  ? config_.falling
                    : config_.standing[stage],
             pruned || cut);
        for (unsigned i = 0; i < models.logs.size(); ++i) {
            auto const detached = tree.section_detached(i);
            if (pruned && !detached)
                show(models.sections[i], config_.sections[i], true);
            else if (models.sections[i].model)
                models.sections[i].model->state.visible = false;
            auto &log = models.logs[i]->state;
            log.visible = detached && !tree.instance.collected.value()[i];
            log.world_transform[3] = glm::vec4{tree.section_position(i), 1};
        }
    }
}
} // namespace lc1
