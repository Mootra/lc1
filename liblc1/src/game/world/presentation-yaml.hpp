#pragma once
#include "lc1/error.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <glm/vec3.hpp>
#include <rfl/yaml.hpp>
#include <utility>

namespace lc1 {
template <class T> T read_presentation_yaml(std::filesystem::path const &path)
{
    std::ifstream stream{path};
    if (!stream)
        throw Error("cannot open presentation file {}", path.string());
    auto result = rfl::yaml::read<T, rfl::NoOptionals, rfl::NoExtraFields>(stream);
    if (!result)
        throw Error("cannot read {}: {}", path.string(), result.error().what());
    return std::move(*result);
}
} // namespace lc1

namespace rfl {
template <> struct Reflector<glm::vec3> {
    using ReflType = std::array<float, 3>;

    static glm::vec3 to(ReflType const &v) { return {v[0], v[1], v[2]}; }

    static ReflType from(glm::vec3 v) { return {v.x, v.y, v.z}; }
};
} // namespace rfl
