#include "lc1/game/world/building-models.hpp"
#include "lc1/game/continent/continent.hpp"
#include "lc1/game/world/model-resources.hpp"
#include "presentation-yaml.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace lc1 {
BuildingModels BuildingModels::load(std::filesystem::path const &path, Continent const &continent,
                                    ModelResources &resources)
{
    struct Library {
        ModelMaterialConfig material;
        std::map<std::string, std::string> models;
    };

    auto const library = read_presentation_yaml<Library>(path);
    auto instantiate = [&](std::string const &key) {
        auto asset = library.models.find(key);
        if (asset == library.models.end() || asset->second.empty())
            throw Error("{}: missing building model '{}'", path.string(), key);
        ModelAssetConfig config;
        config.path = asset->second;
        config.material = library.material;
        return resources.instantiate(config, {});
    };

    BuildingModels result;
    for (std::size_t i = 0; i < continent.foundations().size(); ++i) {
        auto const &f = continent.foundations()[i];
        auto const &profile = f.appearance;
        if (profile.model.empty())
            continue;
        auto model = instantiate(profile.model);
        auto extent = f.bounds.max - f.bounds.min;
        if (profile.quarter_turns % 2)
            std::swap(extent.x, extent.y);
        // The wall mesh spans one storey envelope. The separate roof starts at
        // local Y=1 so its pitch follows the actual ridge, independently of the walls.
        float const height = profile.eaves - f.bottom;
        glm::vec3 const scale{extent.x, height, extent.y};
        if (auto door = model.state.definition().find_node("Door")) {
            // Door and jambs are authored in metres, anchored at the facade.
            auto transform = model.state.local_transforms()[*door];
            transform.scale /= scale;
            model.state.set_local_transform(*door, transform);
        }
        if (auto roof = model.state.definition().find_node("Roof")) {
            auto transform = model.state.local_transforms()[*roof];
            transform.scale.y = profile.rise / height;
            model.state.set_local_transform(*roof, transform);
        }
        model.state.local_bounds = model_bounds(model);
        auto const center = (f.bounds.min + f.bounds.max) * .5F;
        auto transform = glm::translate(glm::mat4{1}, glm::vec3{center.x, f.bottom, center.y});
        transform = glm::rotate(transform, profile.quarter_turns * glm::half_pi<float>(),
                                glm::vec3{0, 1, 0});
        model.state.world_transform = glm::scale(transform, scale);
        result.buildings.emplace(static_cast<std::uint32_t>(i + 1), std::move(model));
    }
    if (auto mill = continent.anchors().find("MillWheel"); mill != continent.anchors().end()) {
        auto &wheel = result.wheel.emplace(instantiate("waterwheel"));
        wheel.state.local_bounds = model_bounds(wheel);
        wheel.state.world_transform = glm::translate(glm::mat4{1}, mill->second);
    }
    return result;
}
} // namespace lc1
