#pragma once

#include "lc1/vk/core/common.hpp"

namespace lc1 {

struct FrameDescriptorHeapCapacities {
    vk::DeviceSize samplers;
    vk::DeviceSize images;
    vk::DeviceSize buffers;
};

// Plans fixed initial heaps with headroom. Image/buffer counts are required minima;
// the resource heap has no acceleration-structure partition in the renderer.
FrameDescriptorHeapCapacities
frame_descriptor_heap_capacities(vk::PhysicalDeviceDescriptorHeapPropertiesEXT const &properties,
                                 vk::DeviceSize image_count, vk::DeviceSize buffer_count);

} // namespace lc1
