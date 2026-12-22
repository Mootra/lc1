#pragma once
#include "lc1/game/world/item-presentation.hpp"
#include "lc1/game/world/tree.hpp"

namespace lc1 {
// Placements share the rigid model, its embedded materials and BLAS.
struct ForestLod {
    float distance;
    scene::Model model;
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
    // Both are required and outlive this presentation.
    scene::Scene *scene_;
    ModelResources *resources_;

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
