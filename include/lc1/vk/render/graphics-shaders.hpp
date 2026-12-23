#pragma once

#include "lc1/vk/resources/shader-object.hpp"

#include <optional>

namespace lc1 {

class CommandBuffer;

// A pass owns its stages through completion of all submitted GPU uses.
// An empty fragment entry selects a vertex-only depth pass.
class GraphicsShaders {
  public:
    GraphicsShaders(Device const &device, std::filesystem::path const &path,
                    std::string const &vertex_entry = "vertMain",
                    std::string const &fragment_entry = "fragMain",
                    std::string const &flat_vertex_entry = {});

    void bind_to_command_buffer(CommandBuffer &commands, bool flat_faces = false) const;

  private:
    ShaderObject vertex_;
    std::optional<ShaderObject> flat_vertex_;
    std::optional<ShaderObject> fragment_;
};

} // namespace lc1
