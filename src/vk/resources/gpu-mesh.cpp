#include "lc1/vk/resources/gpu-mesh.hpp"
#include <cmath>

namespace lc1 {

void GpuMesh::upload_static(Device const &device, std::span<std::byte const> vertices,
                            std::span<std::byte const> auxiliary, MeshUploadBatch *batch)
{
    // Only needed until the copy has finished; one_time_submit waits for that,
    // so it can die at the end of this constructor.
    GpuBuffer staging_vertices{device, vertices.size_bytes(),
                               vk::BufferUsageFlagBits2::eTransferSrc,
                               vma::AllocationCreateFlagBits::eHostAccessSequentialWrite};
    staging_vertices.upload(vertices);

    GpuBuffer staging_auxiliary{device, auxiliary.size_bytes(),
                                vk::BufferUsageFlagBits2::eTransferSrc,
                                vma::AllocationCreateFlagBits::eHostAccessSequentialWrite};
    staging_auxiliary.upload(auxiliary);

    auto const record = [&](vk::raii::CommandBuffer const &command_buffer) {
        command_buffer.copyBuffer(*staging_vertices.raii(), *vertices_.raii(),
                                  vk::BufferCopy{.size = vertices.size_bytes()});

        // The fence wait in one_time_submit only tells the CPU the copy is
        // done; it does not make the GPU's write visible to later GPU reads.
        // This barrier does: its second scope covers every later command on
        // the queue, including the vertex fetch in the frame loop's submits.
        vk::BufferMemoryBarrier2 barrier{
            .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
            .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask = vk::PipelineStageFlagBits2::eVertexAttributeInput |
                            vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR |
                            vk::PipelineStageFlagBits2::eFragmentShader,
            .dstAccessMask =
                vk::AccessFlagBits2::eVertexAttributeRead | vk::AccessFlagBits2::eShaderRead,
            .buffer = *vertices_.raii(),
            .offset = 0,
            .size = vk::WholeSize,
        };
        vk::DependencyInfo dependency;
        dependency.setBufferMemoryBarriers(barrier);
        command_buffer.pipelineBarrier2(dependency);

        command_buffer.copyBuffer(*staging_auxiliary.raii(), *auxiliary_.raii(),
                                  vk::BufferCopy{.size = auxiliary.size_bytes()});

        vk::BufferMemoryBarrier2 barrier2{
            .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
            .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask = vk::PipelineStageFlagBits2::eIndexInput |
                            vk::PipelineStageFlagBits2::eVertexShader |
                            vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR |
                            vk::PipelineStageFlagBits2::eFragmentShader,
            .dstAccessMask = vk::AccessFlagBits2::eIndexRead | vk::AccessFlagBits2::eShaderRead,
            .buffer = *auxiliary_.raii(),
            .offset = 0,
            .size = vk::WholeSize,
        };
        command_buffer.pipelineBarrier2(vk::DependencyInfo{}.setBufferMemoryBarriers(barrier2));
    };
    if (batch) {
        record(batch->commands);
        batch->staging.push_back(std::move(staging_vertices));
        batch->staging.push_back(std::move(staging_auxiliary));
    }
    else {
        one_time_submit(device, record);
    }
}

GpuMesh::GpuMesh(Device const &device, std::span<glm::vec3 const> positions,
                 std::span<FlatFace const> faces, MeshUploadBatch &batch)
    : vertices_{device, positions.size_bytes(),
                vk::BufferUsageFlagBits2::eVertexBuffer | vk::BufferUsageFlagBits2::eTransferDst |
                    vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                    vk::BufferUsageFlagBits2::eAccelerationStructureBuildInputReadOnlyKHR},
      vertex_count_{static_cast<std::uint32_t>(positions.size())},
      auxiliary_{device, faces.size_bytes(),
                 vk::BufferUsageFlagBits2::eTransferDst |
                     vk::BufferUsageFlagBits2::eShaderDeviceAddress},
      index_count_{vertex_count_}, index_type_{vk::IndexType::eNoneKHR}
{
    if (positions.empty() || positions.size() != 3 * faces.size())
        fail("flat faces require three positions per triangle");
    bounds_ = {positions.front(), positions.front()};
    for (auto const &p : positions) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
            fail("flat triangle position must be finite");
        bounds_[0] = glm::min(bounds_[0], p);
        bounds_[1] = glm::max(bounds_[1], p);
    }
    for (auto const &face : faces) {
        auto const length = glm::length(face.normal);
        if (!std::isfinite(length) || length == 0.0F)
            fail("flat triangle normal must be finite and nonzero");
    }
    upload_static(device, std::as_bytes(positions), std::as_bytes(faces), &batch);
}

void GpuMesh::update_bounds(std::span<Vertex const> vertices)
{
    bounds_ = {glm::vec3{std::numeric_limits<float>::max()},
               glm::vec3{std::numeric_limits<float>::lowest()}};
    for (auto const &vertex : vertices) {
        bounds_[0] = glm::min(bounds_[0], vertex.position);
        bounds_[1] = glm::max(bounds_[1], vertex.position);
    }
}

GpuMesh::GpuMesh(Device const &device, std::size_t vertex_count,
                 std::span<std::uint32_t const> indices)
    : vertices_{device, vertex_count * sizeof(Vertex),
                vk::BufferUsageFlagBits2::eVertexBuffer | vk::BufferUsageFlagBits2::eTransferDst |
                    vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                    vk::BufferUsageFlagBits2::eAccelerationStructureBuildInputReadOnlyKHR},
      vertex_count_{static_cast<std::uint32_t>(vertex_count)},
      auxiliary_{device, indices.size_bytes(),
                 vk::BufferUsageFlagBits2::eIndexBuffer | vk::BufferUsageFlagBits2::eTransferDst |
                     vk::BufferUsageFlagBits2::eShaderDeviceAddress |
                     vk::BufferUsageFlagBits2::eAccelerationStructureBuildInputReadOnlyKHR},
      index_count_{static_cast<std::uint32_t>(indices.size())}, index_type_{vk::IndexType::eUint32}
{
    index_staging_.emplace(device, indices.size_bytes(), vk::BufferUsageFlagBits2::eTransferSrc,
                           vma::AllocationCreateFlagBits::eHostAccessSequentialWrite);
    index_staging_->upload(std::as_bytes(indices));
}

vk::AccelerationStructureGeometryKHR GpuMesh::acceleration_geometry() const
{
    vk::AccelerationStructureGeometryTrianglesDataKHR const triangles{
        .vertexFormat = vk::Format::eR32G32B32Sfloat,
        .vertexData = vk::DeviceOrHostAddressConstKHR{vertices_.device_address() +
                                                      offsetof(Vertex, position)},
        .vertexStride = flat_faces() ? sizeof(glm::vec3) : sizeof(Vertex),
        .maxVertex = vertex_count_ - 1,
        .indexType = index_type_,
        .indexData =
            vk::DeviceOrHostAddressConstKHR{flat_faces() ? 0 : auxiliary_.device_address()},
    };
    vk::AccelerationStructureGeometryKHR geometry{
        .geometryType = vk::GeometryTypeKHR::eTriangles,
        .flags = vk::GeometryFlagBitsKHR::eOpaque,
    };
    geometry.geometry.triangles = triangles;
    return geometry;
}

void GpuMesh::update_vertices(Device const &device, vk::raii::CommandBuffer const &commands,
                              std::span<MeshDeformation const> updates, bool ray_queries)
{
    if (updates.empty())
        return;
    // One dependency for the whole idle frame slot, before any of its copies or AS updates.
    vk::MemoryBarrier2 const before_update{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eCopy |
                        vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
        .dstAccessMask = vk::AccessFlagBits2::eTransferWrite |
                         vk::AccessFlagBits2::eAccelerationStructureReadKHR |
                         vk::AccessFlagBits2::eAccelerationStructureWriteKHR};
    commands.pipelineBarrier2(vk::DependencyInfo{}.setMemoryBarriers(before_update));

    std::vector<vk::AccelerationStructureGeometryKHR> geometries(updates.size());
    std::vector<vk::AccelerationStructureBuildGeometryInfoKHR> builds;
    std::vector<vk::AccelerationStructureBuildRangeInfoKHR> ranges(updates.size());
    std::vector<vk::AccelerationStructureBuildRangeInfoKHR const *> range_pointers;
    builds.reserve(updates.size());
    range_pointers.reserve(updates.size());
    for (std::size_t i = 0; i < updates.size(); ++i) {
        auto &mesh = *updates[i].mesh;
        auto const vertices = updates[i].vertices;
        if (vertices.size() != mesh.vertex_count_)
            throw Error("deformation cannot change mesh vertex count");
        mesh.bounds_ = updates[i].bounds;
        if (!mesh.vertex_staging_)
            mesh.vertex_staging_.emplace(device, vertices.size_bytes(),
                                         vk::BufferUsageFlagBits2::eTransferSrc,
                                         vma::AllocationCreateFlagBits::eHostAccessSequentialWrite |
                                             vma::AllocationCreateFlagBits::eMapped);
        mesh.has_tangents_ = updates[i].has_tangents;
        mesh.vertex_staging_->upload(std::as_bytes(vertices));
        if (!mesh.deformation_initialized_) {
            commands.copyBuffer(*mesh.index_staging_->raii(), *mesh.auxiliary_.raii(),
                                vk::BufferCopy{.size = mesh.index_count_ * sizeof(std::uint32_t)});
        }
        else {
            // The slot fence has completed the first copy; topology never changes.
            mesh.index_staging_.reset();
        }
        commands.copyBuffer(*mesh.vertex_staging_->raii(), *mesh.vertices_.raii(),
                            vk::BufferCopy{.size = vertices.size_bytes()});
        if (ray_queries) {
            geometries[i] = mesh.acceleration_geometry();
            if (!mesh.acceleration_structure_)
                mesh.acceleration_structure_.emplace(
                    device, vk::AccelerationStructureTypeKHR::eBottomLevel, geometries[i],
                    mesh.index_count_ / 3,
                    vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastBuild |
                        vk::BuildAccelerationStructureFlagBitsKHR::eAllowUpdate);
            builds.push_back(mesh.acceleration_structure_->build_info(
                geometries[i], mesh.acceleration_initialized_
                                   ? vk::BuildAccelerationStructureModeKHR::eUpdate
                                   : vk::BuildAccelerationStructureModeKHR::eBuild));
            ranges[i].primitiveCount = mesh.index_count_ / 3;
            range_pointers.push_back(&ranges[i]);
            mesh.acceleration_initialized_ = true;
        }
    }
    vk::MemoryBarrier2 const copied{
        .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eVertexAttributeInput |
                        vk::PipelineStageFlagBits2::eIndexInput |
                        vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR |
                        vk::PipelineStageFlagBits2::eFragmentShader,
        .dstAccessMask = vk::AccessFlagBits2::eVertexAttributeRead |
                         vk::AccessFlagBits2::eIndexRead | vk::AccessFlagBits2::eShaderRead};
    commands.pipelineBarrier2(vk::DependencyInfo{}.setMemoryBarriers(copied));
    // Each mesh owns distinct BLAS storage and scratch, so these builds can run independently.
    if (!builds.empty())
        commands.buildAccelerationStructuresKHR(builds, range_pointers);
    vk::MemoryBarrier2 const built{
        .srcStageMask = vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR,
        .srcAccessMask = vk::AccessFlagBits2::eAccelerationStructureWriteKHR,
        .dstStageMask = vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR |
                        vk::PipelineStageFlagBits2::eFragmentShader,
        .dstAccessMask = vk::AccessFlagBits2::eAccelerationStructureReadKHR};
    commands.pipelineBarrier2(vk::DependencyInfo{}.setMemoryBarriers(built));
    for (auto const &update : updates)
        update.mesh->deformation_initialized_ = true;
}

void GpuMesh::ensure_acceleration_structure(Device const &device,
                                            vk::raii::CommandBuffer const &commands) const
{
    if (acceleration_initialized_)
        return;
    auto const geometry = acceleration_geometry();
    acceleration_structure_.emplace(device, vk::AccelerationStructureTypeKHR::eBottomLevel,
                                    geometry, index_count_ / 3);
    acceleration_structure_->build(commands, geometry, index_count_ / 3);
    acceleration_initialized_ = true;
}

void GpuMesh::draw(vk::raii::CommandBuffer const &command_buffer,
                   std::optional<std::uint32_t> index_count) const
{
    command_buffer.bindVertexBuffers(0, *vertices_.raii(), vk::DeviceSize{0});
    if (flat_faces()) {
        command_buffer.draw(index_count.value_or(vertex_count_), 1, 0, 0);
        return;
    }
    command_buffer.bindIndexBuffer(*auxiliary_.raii(), vk::DeviceSize{0}, index_type_);
    spdlog::trace("[GpuMesh] drawing {} vertices, {} indices", vertex_count_, index_count_);
    command_buffer.drawIndexed(index_count.value_or(index_count_), 1, 0, 0, 0);
}

} // namespace lc1

namespace lc1 {

vk::DeviceAddress GpuMesh::vertex_address() const
{
    return vertices_.device_address();
}

vk::DeviceAddress GpuMesh::auxiliary_address() const
{
    return auxiliary_.device_address();
}

std::uint32_t GpuMesh::index_stride() const
{
    return flat_faces() ? 0U : index_type_ == vk::IndexType::eUint16 ? 2U : 4U;
}

bool GpuMesh::has_tangents() const
{
    return has_tangents_;
}

vk::DeviceAddress GpuMesh::acceleration_structure_address() const
{
    return acceleration_structure_.value().address();
}

} // namespace lc1
