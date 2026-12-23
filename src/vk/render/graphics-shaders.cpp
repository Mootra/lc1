#include "lc1/vk/render/graphics-shaders.hpp"

#include "lc1/vk/resources/command-buffer.hpp"

#include <array>

namespace lc1 {

GraphicsShaders::GraphicsShaders(Device const &device, std::filesystem::path const &path,
                                 std::string const &vertex_entry, std::string const &fragment_entry,
                                 std::string const &flat_vertex_entry)
    : vertex_(ShaderObject::load_from_file(
          device, path, vertex_entry, vk::ShaderStageFlagBits::eVertex,
          fragment_entry.empty() ? vk::ShaderStageFlags{} : vk::ShaderStageFlagBits::eFragment))
{
    if (!flat_vertex_entry.empty())
        flat_vertex_.emplace(ShaderObject::load_from_file(
            device, path, flat_vertex_entry, vk::ShaderStageFlagBits::eVertex,
            fragment_entry.empty() ? vk::ShaderStageFlags{} : vk::ShaderStageFlagBits::eFragment));
    if (!fragment_entry.empty())
        fragment_.emplace(ShaderObject::load_from_file(device, path, fragment_entry,
                                                       vk::ShaderStageFlagBits::eFragment));
}

void GraphicsShaders::bind_to_command_buffer(CommandBuffer &commands, bool flat_faces) const
{
    // Explicitly clear unused stages on every pass switch, including fragment
    // for depth-only rendering. No mesh/task shader features are enabled.
    constexpr std::array stages{
        vk::ShaderStageFlagBits::eVertex, vk::ShaderStageFlagBits::eTessellationControl,
        vk::ShaderStageFlagBits::eTessellationEvaluation, vk::ShaderStageFlagBits::eGeometry,
        vk::ShaderStageFlagBits::eFragment};
    std::array<vk::ShaderEXT, 5> const shaders{
        *(flat_faces ? flat_vertex_.value() : vertex_).raii(),
        {},
        {},
        {},
        fragment_ ? *fragment_->raii() : vk::ShaderEXT{}};
    commands.bind_shaders(stages, shaders);
}

} // namespace lc1
