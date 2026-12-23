#pragma once

#include "lc1/tangent-space.hpp"
#include "lc1/vertex.hpp"
#include "lc1/vk/core/common.hpp"
#include "lc1/vk/resources/acceleration-structure.hpp"
#include "lc1/vk/resources/gpu-buffer.hpp"
#include "lc1/vk/resources/one-time-submit.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <optional>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <span>
#include <vector>

namespace lc1 {

class Device;
class GpuMesh;
class CommandBuffer;
class ShaderObject;

struct MeshDeformation {
    // Device addresses and both meshes must survive GPU execution.
    GpuMesh *mesh;
    vk::DeviceAddress groups;
    vk::DeviceAddress transforms;
    std::array<glm::vec3, 2> bounds;
};

// Untextured, two-sided triangles. One flat normal and RGB per triangle, three
// contiguous positions shared by vertex fetch and BLAS construction.
struct FlatFace {
    glm::vec3 normal;
    glm::vec3 color;
};

static_assert(sizeof(FlatFace) == 24 && sizeof(glm::vec3) == 12);

struct MeshUploadBatch {
    vk::raii::CommandBuffer const &commands;
    std::vector<GpuBuffer> &staging;

    // The batch owner keeps staging alive until the upload fence signals.
    void upload(Device const &device, GpuBuffer const &destination,
                std::span<std::byte const> bytes, vk::PipelineStageFlags2 stages,
                vk::AccessFlags2 access) const;
};

// Something drawable: vertex data on the GPU plus how many vertices to draw.
// A resource, loaded once and shared -- a hundred soldiers are a hundred
// DrawItems pointing at one GpuMesh.
class GpuMesh {
  public:
    // Vertex data lives in DEVICE_LOCAL memory, which the CPU usually cannot map.
    // So it goes through a staging buffer: the CPU writes a host-visible copy, and
    // the GPU copies that into the device-local one.
    template <std::unsigned_integral T>
    GpuMesh(Device const &device, std::span<Vertex const> vertices, std::span<T const> indices,
            MeshUploadBatch *batch = nullptr);

    template <std::ranges::contiguous_range Container>
        requires std::unsigned_integral<std::ranges::range_value_t<Container>>
    GpuMesh(Device const &device, std::span<Vertex const> vertices, Container const &indices)
        : GpuMesh(device, vertices, std::span(indices))
    {
    }

    GpuMesh(Device const &device, std::span<glm::vec3 const> positions,
            std::span<FlatFace const> faces, MeshUploadBatch &batch);

    // Allocate per-slot deformable geometry without submitting or waiting on the queue.
    // The bind mesh also supplies the immutable indices and must outlive GPU use.
    GpuMesh(Device const &device, GpuMesh const &source);

    // Binds the vertex buffer and draws. The pipeline must already be bound.
    void draw(vk::raii::CommandBuffer const &command_buffer,
              std::optional<std::uint32_t> index_count = {}) const;

    // Each mesh must come from the deformable constructor and occur once in this batch.
    // Current frame slot must be idle. A descriptor heap must be bound for push data.
    static void update_vertices(Device const &device, CommandBuffer &cmd,
                                ShaderObject const &shader,
                                std::span<MeshDeformation const> updates,
                                AccelerationScratch &scratch);
    // Lazy static BLAS: record before its first ray consumer on the same queue.
    void ensure_acceleration_structure(Device const &device,
                                       vk::raii::CommandBuffer const &commands,
                                       AccelerationScratch &scratch) const;
    bool has_tangents() const;

    // Local-space bounds of the uploaded vertices, retained without CPU geometry.
    std::array<glm::vec3, 2> const &bounds() const { return bounds_; }

    std::uint32_t triangle_count() const { return index_count_ / 3; }

    vk::DeviceAddress acceleration_structure_address() const;
    vk::DeviceAddress vertex_address() const;

    bool flat_faces() const { return index_type_ == vk::IndexType::eNoneKHR; }

    // For flat faces index_stride() is zero and the auxiliary buffer holds face attributes.
    vk::DeviceAddress auxiliary_address() const;
    std::uint32_t index_stride() const;

  private:
    void upload_static(Device const &device, std::span<std::byte const> vertices,
                       std::span<std::byte const> auxiliary, MeshUploadBatch *batch);
    void update_bounds(std::span<Vertex const> vertices);
    std::array<glm::vec3, 2> bounds_{};
    vk::AccelerationStructureGeometryKHR acceleration_geometry() const;

    GpuBuffer vertices_;
    std::uint32_t vertex_count_;
    GpuMesh const *source_ = nullptr;
    std::optional<GpuBuffer> auxiliary_;

    GpuBuffer const &auxiliary() const { return source_ ? *source_->auxiliary_ : *auxiliary_; }

    std::uint32_t index_count_;
    vk::IndexType index_type_;
    mutable std::optional<AccelerationStructure> acceleration_structure_;
    mutable bool acceleration_initialized_ = false;
    bool has_tangents_ = false;
};

template <std::unsigned_integral T>
inline GpuMesh::GpuMesh(Device const &device, std::span<Vertex const> vertices,
                        std::span<T const> indices, MeshUploadBatch *batch)
    : vertices_{device, vertices.size_bytes(),
                vk::BufferUsageFlagBits2::eVertexBuffer | vk::BufferUsageFlagBits2::eTransferDst |
                    vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                    vk::BufferUsageFlagBits2::eAccelerationStructureBuildInputReadOnlyKHR},
      vertex_count_{static_cast<std::uint32_t>(vertices.size())},
      auxiliary_{std::in_place, device, (indices.size_bytes() + 3) & ~std::size_t{3},
                 vk::BufferUsageFlagBits2::eIndexBuffer | vk::BufferUsageFlagBits2::eTransferDst |
                     vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                     vk::BufferUsageFlagBits2::eAccelerationStructureBuildInputReadOnlyKHR},
      index_count_(static_cast<std::uint32_t>(indices.size())),
      index_type_(vk::IndexTypeValue<T>::value),
      has_tangents_(!vertices.empty() && std::ranges::all_of(vertices, valid_tangent_frame))
{
    update_bounds(vertices);
    if (vertex_count_ == 0 || index_count_ == 0 || index_count_ % 3 != 0 ||
        (index_type_ != vk::IndexType::eUint16 && index_type_ != vk::IndexType::eUint32))
        fail("ray query meshes require nonempty indexed triangles with uint16/uint32 indices");
    upload_static(device, std::as_bytes(vertices), std::as_bytes(indices), batch);
    spdlog::debug("[GpuMesh] loaded {} vertices, {} indices", vertex_count_, index_count_);
}

} // namespace lc1
