#pragma once

#include "lc1/scene/lights/light.hpp"
#include "lc1/vk/render/ray-query-scene.hpp"
#include "lc1/vk/render/render-data.hpp"
#include "lc1/vk/resources/descriptor-heap-cache.hpp"
#include "lc1/vk/resources/descriptor-heap.hpp"
#include "lc1/vk/resources/gpu-image.hpp"
#include "lc1/vk/resources/gpu-mesh.hpp"
#include <cstring>
#include <memory>

#include <optional>
#include <utility>
#include <vector>

namespace lc1 {

class GpuMesh;
struct FrameScene;

struct ShadowAttachments {
    std::optional<GpuImage> visibility;
    std::optional<GpuImage> depth;
};

// One independently reusable set of drawing resources. The caller must wait
// for its previous GPU use before recording, replacing or destroying it.
// Device and Renderer must outlive these resources.
struct FrameResources {
    vk::SampleCountFlagBits attachment_samples = vk::SampleCountFlagBits::e1;
    FrameResources(Device const &device, std::uint32_t capacity,
                   std::unique_ptr<DescriptorHeap> heap, GpuBuffer camera, GpuBuffer lights,
                   GpuBuffer temporal, GpuBuffer tone_map, GpuBuffer cloud);

    ~FrameResources() = default;
    FrameResources(FrameResources const &) = delete;
    FrameResources &operator=(FrameResources const &) = delete;
    FrameResources(FrameResources &&) = default;
    // Preserve heap/cache identity and the lifetime of resources referenced by descriptors.
    FrameResources &operator=(FrameResources &&) = delete;

    // Independent dynamic geometry/BLAS per frame slot, reused after its fence.
    struct SkinnedGeometry {
        GpuMesh const *source = nullptr;
        std::unique_ptr<GpuMesh> mesh;
        std::weak_ptr<std::vector<glm::mat4x3> const> pose;
    };

    std::vector<SkinnedGeometry> skinned_geometry;
    // Compact transforms for vertex and compute shaders, rewritten after this slot's fence.
    std::optional<GpuBuffer> skin_transforms;
    RayQueryScene ray_scene;
    ShadowAttachments shadow;
    // Written alongside raw visibility. xyz is world position; w is packed normal or -1 for sky.
    std::optional<GpuImage> scene_surface;
    std::optional<GpuBuffer> ddgi_uniform;
    std::optional<GpuBuffer> ddgi_geometry;
    std::optional<GpuBuffer> ddgi_emitters;
    std::optional<GpuImage> ddgi_rays;
    std::optional<GpuImage> ddgi_emission;
    std::optional<GpuImage> ddgi_candidates;
    std::optional<std::array<glm::vec4, 4>> ddgi_candidate_origins;
    // Borrowed mesh identities, never dereferenced; only emitting placements affect the list.
    std::vector<std::pair<GpuMesh const *, glm::mat4>> ddgi_candidate_emitters;
    std::optional<GpuImage> ddgi_resolved;
    std::optional<HeapIndex> ddgi_index;
    std::array<std::optional<HeapIndex>, 8> ddgi_images;
    std::optional<HeapIndex> ddgi_sampler;
    // Main material pass attachments; created lazily from the output extent.
    std::optional<GpuImage> depth_image;
    std::optional<GpuImage> color_image;
    // Single-sampled linear HDR resolve, kept for tone mapping and debug readback.
    std::optional<GpuImage> hdr_image;
    std::array<std::optional<GpuImage>, 2> bloom_images;
    std::array<std::optional<HeapIndex>, 2> bloom_indices;
    std::optional<HeapIndex> bloom_sampler;
    // Volumetric clouds: marched radiance/transmittance, then the HDR image with the
    // layer composited into it. Both are created lazily from the output extent; the
    // depth and shape-volume slots borrow resources owned by the caller.
    std::optional<GpuImage> cloud_image;
    std::optional<GpuImage> hdr_cloud_image;
    std::optional<HeapIndex> cloud_image_index;
    std::optional<HeapIndex> hdr_cloud_index;
    std::optional<HeapIndex> cloud_depth_index;
    std::optional<HeapIndex> cloud_noise_index;
    std::optional<HeapIndex> cloud_detail_index;
    std::optional<HeapIndex> cloud_noise_sampler;

    struct PushData {
        HeapIndex camera_index; // view projection
        HeapIndex lights_index;
        HeapIndex object_data_index; // model
        HeapIndex material_index;
        HeapIndex shadow_visibility_index;
        HeapIndex diffuse_gi_index;
        vk::DeviceAddress skin_groups;
        vk::DeviceAddress skin_transforms;
        vk::DeviceAddress flat_faces;
    };

    using CameraBufferObject = CameraData;
    using LightsBufferObject = LightsData;
    using ObjectBufferObject = ObjectData;

    struct MaterialBufferObject {
        glm::vec4 base_color_factor;
        float metallic_factor;
        float roughtness_factor;
        HeapIndex base_color_texture_index;
        HeapIndex base_color_texture_sampler_index;
        HeapIndex metallic_roughness_texture_index;
        HeapIndex metallic_roughness_texture_sampler_index;

        float normal_scale;
        HeapIndex normal_texture_index;
        HeapIndex normal_texture_sampler_index;

        float occlusion_strength;
        HeapIndex occlusion_texture_index;
        HeapIndex occlusion_texture_sampler_index;

        glm::vec3 emissive_factor;
        HeapIndex emissive_texture_index;
        HeapIndex emissive_texture_sampler_index;

        std::uint32_t flags;
    };

    // One mapped allocation per table. Descriptors point to aligned records, never to padding.
    template <typename T> struct UniformTable {
        UniformTable(Device const &device, DescriptorHeap &heap, std::uint32_t capacity);

        void write(std::size_t index, T const &value)
        {
            std::memcpy(mapped + index * stride, &value, sizeof(T));
        }

        void flush(std::size_t count) const
        {
            if (count)
                buffer.flush(0, stride * count);
        }

        vk::DeviceSize stride;
        GpuBuffer buffer;
        // Borrowed from the persistent VMA mapping, stable across frame moves.
        std::byte *mapped;
        std::vector<HeapIndex> indices;
    };

    // Per-slot heaps keep descriptor writes isolated from other in-flight frames.
    // Heap is immovable; its owning pointer preserves identity when this frame moves.
    std::unique_ptr<DescriptorHeap> descriptor_heap;
    std::unique_ptr<DescriptorHeapCache> descriptor_cache;
    PassData pass_data;
    std::optional<HeapIndex> surface_index;
    std::optional<HeapIndex> history_visibility_index;
    std::optional<HeapIndex> history_surface_index;
    std::optional<HeapIndex> resolved_visibility_index;
    std::optional<HeapIndex> hdr_index;

    void upload_uniforms(FrameScene const &scene);

    HeapIndex image_index(std::optional<HeapIndex> &slot, GpuImage const &image);

    HeapIndex sampler_index(std::optional<HeapIndex> &slot, vk::SamplerCreateInfo const &info);

    // Sorted particle instances, owned by this frame slot until its fence completes.
    std::optional<GpuBuffer> particle_instances;
    // Text geometry for this slot. Host-visible and rebuilt by the text pass
    // during recording; the two passes need separate buffers because the GPU
    // reads them only after the whole frame has been recorded.
    std::optional<GpuBuffer> world_text_vertices;
    std::optional<GpuBuffer> screen_text_vertices;
    // The frame's single font atlas and sampler, shared by both text passes.
    std::optional<HeapIndex> font_atlas_index;
    std::optional<HeapIndex> font_sampler_index;

    GpuBuffer camera_buffer;
    GpuBuffer lights_buffer;
    GpuBuffer temporal_buffer;
    GpuBuffer tone_map_buffer;
    // Cloud layer parameters; rebuilt every frame the cloud pass runs.
    GpuBuffer cloud_buffer;
    HeapIndex camera_index{};
    HeapIndex lights_index{};
    HeapIndex cloud_index{};
    std::optional<HeapIndex> shadow_visibility_index;
    UniformTable<ObjectData> objects;
    UniformTable<MaterialBufferObject> materials;
    // Draws sharing a material use the same record in this frame.
    std::vector<HeapIndex> material_indices;
    std::vector<HeapIndex> material_images;
    std::vector<HeapIndex> material_samplers;
};

static_assert(sizeof(FrameResources::PushData) == 48);
static_assert(sizeof(glm::mat4x3) == 12 * sizeof(float));
static_assert(offsetof(FrameResources::MaterialBufferObject, emissive_factor) == 64);
static_assert(sizeof(FrameResources::MaterialBufferObject) == 88);

} // namespace lc1
