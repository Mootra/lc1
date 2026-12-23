#pragma once

#include "lc1/vk/render/draw-item.hpp"
#include "lc1/vk/render/graphics-shaders.hpp"
#include "lc1/vk/resources/command-buffer.hpp"
#include "lc1/vk/resources/gpu-mesh.hpp"
#include "vertex-input.hpp"

namespace lc1::detail {
// Local to one pass. The depth prepass, visibility and HDR passes must agree
// on winding, vertex fetch and which faces survive backface culling.
class MeshRasterState {
  public:
    void apply(CommandBuffer &cmd, GraphicsShaders const &shaders, DrawItem const &item)
    {
        auto const &commands = cmd.raii();
        bool const flat = item.mesh->flat_faces();
        using Kind = GraphicsShaders::VertexKind;
        auto const kind = flat                                        ? Kind::Flat
                          : item.skin_transforms && !item.source_mesh ? Kind::Skinned
                                                                      : Kind::Regular;
        if (kind_ != kind) {
            shaders.bind_to_command_buffer(cmd, kind);
            kind_ = kind;
        }
        if (flat_ != flat) {
            auto binding = vertex_binding_description();
            constexpr auto attributes = vertex_attribute_descriptions();
            if (flat)
                binding.stride = sizeof(glm::vec3);
            commands.setVertexInputEXT(binding,
                                       std::span{attributes}.first(flat ? 1 : attributes.size()));
            commands.setCullMode(flat ? vk::CullModeFlagBits::eNone : vk::CullModeFlagBits::eBack);
            flat_ = flat;
        }
        bool const reflected = glm::determinant(glm::mat3{item.model_matrix}) < 0.0F;
        if (reflected_ != reflected) {
            commands.setFrontFace(reflected ? vk::FrontFace::eClockwise
                                            : vk::FrontFace::eCounterClockwise);
            reflected_ = reflected;
        }
    }

  private:
    std::optional<GraphicsShaders::VertexKind> kind_;
    std::optional<bool> flat_;
    std::optional<bool> reflected_;
};
} // namespace lc1::detail
