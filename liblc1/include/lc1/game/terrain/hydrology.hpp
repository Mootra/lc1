#pragma once

#include "lc1/game/terrain/terrain.hpp"

#include <glm/gtx/hash.hpp>
#include <limits>
#include <unordered_map>

namespace lc1 {

// One contiguous wet interval in a column. Coordinates in grid units, depth in metres.
struct WaterColumn {
    int x, y, z;
    float depth;
    bool operator==(WaterColumn const &) const = default;
};

struct WaterState {
    std::uint64_t step = 0;
    double remainder = 0;
    double vapor = 0;
    std::vector<double> runoff{};
    std::vector<WaterColumn> columns{};
};

struct WaterSurface {
    static constexpr double step_seconds = 0.25;
    bool raining = false;
    std::vector<WaterColumn> columns;
    std::vector<glm::vec3> springs;
    std::vector<glm::vec3> rapids;
    std::vector<glm::vec2> velocity; // Mean horizontal transport in m/s, aligned with columns.
    std::vector<glm::vec4> damp;     // Last waterline XYZ and remaining wetness.
    std::vector<glm::vec3> impacts;
    std::vector<bool> exposed; // Sky-connected columns in the same order as columns.
    float depth_at(glm::vec3 point) const;
};

class Hydrology {
  public:
    void load(Continent const &land, Terrain const &terrain, WaterState const &saved);
    void update(Continent const &land, Terrain const &terrain, float seconds);
    void reshape(Continent const &land, Terrain const &terrain, Terrain const &previous = {});
    WaterState save() const;

    bool pristine() const { return generated_ && step_ == 0 && remainder_ == 0; }

    auto const &surface() const { return surface_; }

  private:
    struct Span {
        int bottom, ceiling;
    };

    struct Basin {
        float elevation;
        int outlet;
        std::vector<glm::ivec3> rain_cells;
        double spring_rate = 0;
    };

    Span interval(Continent const &land, Terrain const &terrain, glm::ivec3 point);

    struct Spring {
        glm::ivec3 vent;
        int basin;
        float rate;
        float head;
    };

    std::vector<Spring> springs_;
    std::vector<glm::vec3> flowing_;
    std::vector<glm::vec3> rapids_;
    std::unordered_map<glm::ivec3, float> damp_;
    std::vector<glm::vec3> impacts_;
    void publish();
    void weather();
    void flow(Continent const &land, Terrain const &terrain);
    std::unordered_map<glm::ivec3, Span> spans_;

    struct Column {
        float depth{};
        glm::vec2 transport{};
        int previous_top = std::numeric_limits<int>::max();
    };

    std::unordered_map<glm::ivec3, Column> water_;
    std::unordered_map<glm::ivec2, int> edited_top_;
    std::vector<Basin> basins_;
    int width_ = 0;
    std::uint64_t step_ = 0;
    double remainder_ = 0;
    double vapor_ = 0;
    bool raining_ = false;
    bool generated_ = false;
    std::vector<double> runoff_;
    std::shared_ptr<WaterSurface const> surface_;
};
} // namespace lc1
