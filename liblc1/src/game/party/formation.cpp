#include "lc1/game/party/formation.hpp"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <numbers>

namespace lc1 {
float Formation::pitch(float diameter) const
{
    auto const multiplier = shape == FormationShape::Loose        ? 1.8F
                            : shape == FormationShape::ShieldWall ? .55F
                                                                  : 1.F;
    return std::max(diameter + .12F, spacing * multiplier);
}

std::vector<FormationSlot> formation_slots(Formation const &group, float diameter)
{
    auto const n = static_cast<unsigned>(group.members.size());
    std::vector<FormationSlot> result;
    if (!n)
        return result;
    result.reserve(n);
    auto const angle = glm::radians(group.yaw);
    glm::vec2 const forward{-std::sin(angle), -std::cos(angle)}, right{-forward.y, forward.x};
    glm::vec2 const origin{group.x, group.z};
    using enum FormationShape;
    auto shape = group.shape;
    float const pitch = group.pitch(diameter);
    if (shape == Square && n >= 4 && !group.passage) {
        auto const side = static_cast<unsigned>(std::ceil(std::sqrt(float(n))));
        auto const perimeter = 4 * (side - 1);
        // Distribute the outer rank along all four sides before filling the interior.
        for (unsigned i = 0; i < std::min(n, perimeter); ++i) {
            auto const edge = i * 4 / std::min(n, perimeter);
            auto const begin = (edge * std::min(n, perimeter) + 3) / 4;
            auto const end = ((edge + 1) * std::min(n, perimeter) + 3) / 4;
            float const along = -.5F * (side - 1) + float(i - begin) * (side - 1) / (end - begin);
            glm::vec2 const normals[]{forward, right, -forward, -right};
            auto const normal = normals[edge];
            auto const tangent = normals[(edge + 1) % 4];
            result.push_back(
                {origin + pitch * (normal * (.5F * (side - 1)) + tangent * along), normal, true});
        }
        for (unsigned i = perimeter; i < n; ++i) {
            auto const inner = side - 2;
            auto const x = float((i - perimeter) % inner) - .5F * (inner - 1);
            auto const z = float((i - perimeter) / inner) - .5F * (inner - 1);
            result.push_back({origin + pitch * (right * x - forward * z), forward, false});
        }
        return result;
    }
    if ((shape == Circle || shape == Square) && !group.passage) {
        if (n == 1)
            return {{origin, forward, true}};
        for (unsigned i = 0; i < n; ++i) {
            float const a = 2 * std::numbers::pi_v<float> * i / n;
            auto const radial = forward * std::cos(a) + right * std::sin(a);
            auto const offset = radial * (.5F * pitch / std::sin(std::numbers::pi_v<float> / n));
            result.push_back({origin + offset, radial, true});
        }
        return result;
    }
    auto const width = std::min(n, group.passage         ? group.passage
                                   : group.columns       ? group.columns
                                   : shape == Column     ? 2U
                                   : shape == ShieldWall ? (n + 1) / 2
                                                         : n);
    unsigned row = 0;
    while (result.size() < n) {
        auto const rank = std::min<unsigned>(n - result.size(),
                                             shape == Wedge ? std::min(width, row + 1) : width);
        for (unsigned col = 0; col < rank; ++col)
            result.push_back(
                {origin + pitch * ((float(col) - .5F * (rank - 1)) * right - float(row) * forward),
                 forward, row == 0});
        ++row;
    }
    return result;
}

std::vector<glm::vec2> deployment_centers(std::vector<Formation> const &groups, glm::vec2 point,
                                          float yaw, unsigned columns, float diameter)
{
    glm::vec2 const right{std::cos(glm::radians(yaw)), -std::sin(glm::radians(yaw))};
    std::vector<glm::vec2> result;
    float total = 0;
    for (auto group : groups) {
        group.x = group.z = group.yaw = 0;
        group.passage = 0;
        if (columns)
            group.columns = columns;
        float half = 0;
        for (auto slot : formation_slots(group, diameter))
            half = std::max(half, std::abs(slot.position.x));
        half += std::max(.8F, diameter * .5F + .4F);
        result.push_back(point + right * (total + half));
        total += 2 * half;
    }
    for (auto &p : result)
        p -= right * (total * .5F);
    return result;
}
} // namespace lc1
