#include "lc1/game/world/tree-presentation.hpp"
#include "lc1/game/resources/catalog.hpp"
#include "presentation-yaml.hpp"
#include <algorithm>

namespace lc1 {
namespace {
struct TreeModels {
    std::vector<std::string> standing;
    std::string falling;
    std::string stump;
    std::array<std::string, 3> sections;
    std::string animation;
    std::string pivot;
};
} // namespace

TreePresentation::TreePresentation(std::filesystem::path const &path, std::span<Tree const> trees,
                                   scene::Scene &scene, ModelResources &resources,
                                   ItemPresentation const &items)
{
    if (trees.empty())
        return;
    auto const config = read_presentation_yaml<TreeModels>(path);
    if (config.standing.empty())
        throw Error("{}: no standing tree model", path.string());
    auto const load = [&](std::string const &name) {
        if (name.empty())
            throw Error("{}: empty tree model path", path.string());
        ModelAssetConfig asset;
        asset.path = name;
        return resources.instantiate(asset, {});
    };
    std::vector<scene::Model> standing;
    for (auto const &name : config.standing)
        standing.push_back(load(name));

    struct AnimatedAsset {
        scene::Model model;
        std::size_t animation;
        std::size_t pivot;
    };

    // Clip and node indices are local to the individual GLB.
    auto const bind = [&](std::string const &name) {
        auto model = load(name);
        auto const &definition = model.state.definition();
        auto const animation = definition.find_animation(config.animation);
        auto const pivot = definition.find_node(config.pivot);
        if (!animation || !pivot)
            throw Error("{} requires animation '{}' and node '{}'", name, config.animation,
                        config.pivot);
        return AnimatedAsset{std::move(model), *animation, *pivot};
    };
    auto const falling = bind(config.falling);
    auto const stump = bind(config.stump);
    std::array const sections{bind(config.sections[0]), bind(config.sections[1]),
                              bind(config.sections[2])};
    for (auto const &tree : trees) {
        auto &instance = instances_[tree.keyid];
        auto const transform = glm::translate(glm::mat4{1}, tree.position());
        auto const place = [&](scene::Model const &model) {
            auto *placement = scene.add_model(model);
            placement->state.world_transform = transform;
            return placement;
        };
        auto const place_animated = [&](AnimatedAsset const &asset) {
            return Animated{place(asset.model), asset.animation, asset.pivot};
        };
        for (auto const &model : standing)
            instance.standing.push_back(place(model));
        instance.falling = place_animated(falling);
        instance.stump = place_animated(stump);
        for (std::size_t i = 0; i < sections.size(); ++i)
            instance.sections[i] = place_animated(sections[i]);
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
        auto const &models = instances_.at(tree.keyid);
        auto const pruned = tree.instance.pruned.value();
        auto const cut = tree.instance.cuts == tree.definition.cuts_required;
        auto const stage = std::min<std::size_t>(tree.instance.cuts, models.standing.size() - 1);
        for (std::size_t i = 0; i < models.standing.size(); ++i)
            models.standing[i]->state.visible = !pruned && !cut && i == stage;
        auto const animate = [&](Animated const &part, bool visible) {
            auto &pose = part.model->state;
            pose.visible = visible;
            if (!visible)
                return;
            pose.play_animation(part.animation, false);
            pose.update_animation(tree.instance.fall_time);
            auto transform = pose.local_transforms()[part.pivot];
            auto const &offset = tree.instance.log_offset;
            transform.translation += glm::vec3{offset[0], offset[1], offset[2]};
            pose.set_local_transform(part.pivot, transform);
        };
        animate(models.falling, cut && !pruned);
        animate(models.stump, pruned);
        for (unsigned i = 0; i < models.logs.size(); ++i) {
            auto const detached = tree.section_detached(i);
            animate(models.sections[i], pruned && !detached);
            auto &log = models.logs[i]->state;
            log.visible = detached && !tree.instance.collected.value()[i];
            log.world_transform[3] = glm::vec4{tree.section_position(i), 1};
        }
    }
}
} // namespace lc1
