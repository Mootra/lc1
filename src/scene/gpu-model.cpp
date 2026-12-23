#include "lc1/scene/gpu-model.hpp"

#include "lc1/error.hpp"

#include <array>
#include <glm/gtx/hash.hpp>
#include <limits>
#include <unordered_map>
#include <utility>

namespace lc1::scene {
namespace {
struct InfluenceHash {
    std::size_t operator()(VertexInfluences const &value) const
    {
        return std::hash<glm::uvec4>{}(value.joints) ^ (std::hash<glm::vec4>{}(value.weights) << 1);
    }
};

} // namespace

GpuModel::GpuModel(Device const &device, ModelDefinition::Source model,
                   MaterialInfo const &texture_overrides)
    : definition_(std::move(model).definition()), skins_(std::move(model).skins())
{
    if (!skins_.empty())
        node_skins_.resize(definition_.nodes().size());
    joint_bounds_.reserve(skins_.size());
    skin_groups_.resize(skins_.size());
    std::vector<std::uint32_t> indices;
    for (std::size_t i = 0; i < skins_.size(); ++i) {
        auto const &mesh = skins_[i];
        node_skins_[mesh.node] = i;
        auto &boxes = joint_bounds_.emplace_back(
            mesh.skin.joints.size(), std::array{glm::vec3{std::numeric_limits<float>::max()},
                                                glm::vec3{std::numeric_limits<float>::lowest()}});
        for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
            auto const &influence = mesh.influences[v];
            for (int j = 0; j < 4; ++j) {
                if (influence.weights[j] == 0)
                    continue;
                auto &box = boxes[influence.joints[j]];
                box[0] = glm::min(box[0], mesh.vertices[v].position);
                box[1] = glm::max(box[1], mesh.vertices[v].position);
            }
        }
        // Hand-built assets may bind a different topology to the same source mesh.
        // Only fetch directly from its vertex buffer when the binding matches exactly.
        auto const source_mesh = *definition_.nodes()[mesh.node].mesh_index;
        if (!std::ranges::equal(model.vertices(source_mesh), mesh.vertices) ||
            !std::ranges::equal(model.indices(source_mesh), mesh.indices))
            skin_groups_[i].alternate_mesh = std::make_unique<GpuMesh>(
                device, std::span<Vertex const>{mesh.vertices}, mesh.indices);
        auto &groups = skin_groups_[i];
        groups.indices = indices.size() * sizeof(std::uint32_t);
        std::unordered_map<VertexInfluences, std::uint32_t, InfluenceHash> seen;
        for (std::size_t v = 0; v < mesh.influences.size(); ++v) {
            auto const [it, inserted] = seen.try_emplace(mesh.influences[v], seen.size());
            if (inserted)
                groups.representatives.push_back(static_cast<std::uint32_t>(v));
            indices.push_back(it->second);
        }
    }
    if (model.mesh_count()) {
        meshes_.reserve(model.mesh_count());
        std::vector<GpuBuffer> staging;
        staging.reserve(2 * model.mesh_count() + !indices.empty());
        one_time_submit(device, [&](vk::raii::CommandBuffer const &commands) {
            MeshUploadBatch batch{commands, staging};
            for (std::size_t i = 0; i < model.mesh_count(); ++i)
                meshes_.emplace_back(device, model.vertices(i), model.indices(i), &batch);
            if (indices.empty())
                return;

            // The group table is immutable bind data. Upload it with the meshes and
            // make the copy visible to both raster skinning and ray geometry updates.
            auto const bytes = std::as_bytes(std::span{indices});
            group_indices_.emplace(device, bytes.size(),
                                   vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                                       vk::BufferUsageFlagBits2::eTransferDst);
            batch.upload(device, *group_indices_, bytes,
                         vk::PipelineStageFlagBits2::eVertexShader |
                             vk::PipelineStageFlagBits2::eComputeShader,
                         vk::AccessFlagBits2::eShaderRead);
        });
    }
    if (group_indices_) {
        auto const base = group_indices_->device_address();
        for (auto &groups : skin_groups_)
            if (!groups.representatives.empty())
                groups.indices += base;
    }
    auto source = std::move(model).embedded_materials();
    mesh_materials_ = std::move(source.mesh_materials);
    std::vector<std::array<GpuTexture const *, 2>> uploaded(source.images.size());
    auto const upload = [&](std::optional<std::size_t> image_index, TextureColorSpace space,
                            MaterialTexture override) -> MaterialTexture {
        if (override.texture)
            return override;
        if (!image_index)
            return {};
        auto const &image = source.images.at(*image_index);
        auto &texture = uploaded[*image_index][space == TextureColorSpace::Srgb ? 0 : 1];
        if (!texture) {
            material_textures_.push_back(std::make_unique<GpuTexture>(
                device, vk::Extent2D{image.extent.x, image.extent.y}, image.rgba, space));
            texture = material_textures_.back().get();
        }
        return {.texture = texture};
    };
    materials_.reserve(source.materials.size());
    for (auto const &material : source.materials) {
        materials_.push_back({
            .parameters = material.parameters,
            .base_color =
                upload(material.base_color, TextureColorSpace::Srgb, texture_overrides.base_color),
            .metallic_roughness = upload(material.metallic_roughness, TextureColorSpace::Linear,
                                         texture_overrides.metallic_roughness),
            .normal = upload(material.normal, TextureColorSpace::Linear, texture_overrides.normal),
            .emissive =
                upload(material.emissive, TextureColorSpace::Srgb, texture_overrides.emissive),
        });
    }
}

GpuModel::GpuModel(GpuMesh mesh) : definition_(1, {{.name = "Mesh", .mesh_index = 0}})
{
    meshes_.push_back(std::move(mesh));
}

GpuModel::GpuModel(std::vector<GpuMesh> meshes, ModelDefinition definition)
    : meshes_(std::move(meshes)), definition_(std::move(definition))
{
    for (auto const &node : definition_.nodes())
        if (node.mesh_index && *node.mesh_index >= meshes_.size())
            fail("GPU model mesh index is out of range");
}

std::array<glm::vec3, 2> GpuModel::skin_bounds(std::size_t index,
                                               std::span<glm::mat4 const> matrices) const
{
    auto const &mesh = skins_[index];
    auto const inverse_mesh = glm::inverse(matrices[mesh.node]);
    glm::vec3 lower{std::numeric_limits<float>::max()};
    glm::vec3 upper{std::numeric_limits<float>::lowest()};
    // A vertex is a nonnegative weighted blend of its joint transforms. The box
    // enclosing every joint's transformed contributors therefore encloses that blend.
    for (std::size_t j = 0; j < mesh.skin.joints.size(); ++j) {
        auto const &[lo, hi] = joint_bounds_[index][j];
        if (lo.x > hi.x)
            continue;
        glm::mat4x3 const transform{inverse_mesh * matrices[mesh.skin.joints[j]] *
                                    mesh.skin.inverse_bind_matrices[j]};
        auto min = transform[3];
        auto max = transform[3];
        for (int axis = 0; axis < 3; ++axis) {
            auto const a = transform[axis] * lo[axis];
            auto const b = transform[axis] * hi[axis];
            min += glm::min(a, b);
            max += glm::max(a, b);
        }
        lower = glm::min(lower, min);
        upper = glm::max(upper, max);
    }
    // Source accepts weight sums within 1e-4 of one. Include that error and rounding.
    auto const pad = 2e-4F * (glm::vec3{1} + glm::max(glm::abs(lower), glm::abs(upper)));
    return {lower - pad, upper + pad};
}

ModelDefinition const &GpuModel::definition() const &
{
    return definition_;
}

std::span<GpuMesh const> GpuModel::meshes() const &
{
    return meshes_;
}

bool GpuModel::has_embedded_materials() const
{
    return !mesh_materials_.empty();
}

MaterialInfo const &GpuModel::embedded_material(std::size_t mesh_index) const
{
    return materials_[mesh_materials_[mesh_index]];
}

} // namespace lc1::scene
