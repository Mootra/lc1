#pragma once
#include "lc1/game/world/item-presentation.hpp"
#include "lc1/game/world/tree.hpp"

#include <memory>

namespace lc1 {
// Placements share the rigid model, its embedded materials and BLAS.
struct ForestLod {
    float distance;
    scene::Model model;
    // Only the final LOD provides CPU geometry for batching on the streaming worker.
    std::shared_ptr<scene::ModelDefinition::Source const> batch{};
};

struct TreeModels {
    std::vector<std::string> standing;
    std::string falling;
    std::string stump;
    std::array<std::string, 3> sections;
    std::string animation;
    std::string pivot;

    struct Lod {
        float distance;
        std::string path;
    };

    rfl::DefaultVal<float> full_detail_distance{16.F};
    rfl::DefaultVal<std::vector<Lod>> forest_lods{};
    rfl::DefaultVal<std::string> forest_batch{};

    static TreeModels load(std::filesystem::path const &path);
    std::vector<ForestLod> forest(ModelResources &resources) const;
};

// Scene owns every placement and outlives this component.
class TreePresentation {
  public:
    TreePresentation(TreeModels const &config, std::span<Tree const> trees, scene::Scene &scene,
                     ModelResources &resources, ItemPresentation const &items);
    void update(std::span<Tree const> trees);

  private:
    // Stable configuration paths are borrowed for the lifetime of the presentation.
    TreeModels const *config_;
    // Required borrows, all outlive this presentation.
    scene::Scene *scene_;
    ModelResources *resources_;
    ItemPresentation const *items_;

    struct Part {
        scene::Model *model = nullptr;
        std::string const *path = nullptr;
        std::size_t animation = 0;
        std::size_t pivot = 0;
    };

    struct Instance {
        Part trunk;
        std::array<Part, 3> sections;
        std::array<scene::Model *, 3> logs;
    };

    std::map<std::uint32_t, Instance> instances_;
};
} // namespace lc1
