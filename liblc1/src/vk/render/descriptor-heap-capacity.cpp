#include "lc1/vk/render/descriptor-heap-capacity.hpp"

#include <algorithm>

namespace lc1 {

FrameDescriptorHeapCapacities
frame_descriptor_heap_capacities(vk::PhysicalDeviceDescriptorHeapPropertiesEXT const &properties,
                                 vk::DeviceSize image_count, vk::DeviceSize buffer_count)
{
    constexpr vk::DeviceSize initial_capacity = 65'536;
    auto const aligned_offset = [](vk::DeviceSize offset, vk::DeviceSize stride,
                                   vk::DeviceSize limit) {
        if (stride == 0 || offset > limit)
            throw Error("DescriptorHeap: invalid device layout (offset={}, stride={}, limit={})",
                        offset, stride, limit);
        auto const padding = (stride - offset % stride) % stride;
        if (padding > limit - offset)
            throw Error("DescriptorHeap: reserved range alignment exceeds device limit {}", limit);
        return offset + padding;
    };
    if (properties.samplerHeapAlignment > properties.maxSamplerHeapSize ||
        properties.resourceHeapAlignment > properties.maxResourceHeapSize ||
        properties.bufferDescriptorSize == 0)
        throw Error("DescriptorHeap: device heap sizes cannot support the required layout");

    auto const sampler_offset =
        aligned_offset(properties.minSamplerHeapReservedRange, properties.samplerDescriptorSize,
                       properties.maxSamplerHeapSize);
    auto const sampler_capacity =
        (properties.maxSamplerHeapSize - sampler_offset) / properties.samplerDescriptorSize;
    auto const image_offset =
        aligned_offset(properties.minResourceHeapReservedRange, properties.imageDescriptorSize,
                       properties.maxResourceHeapSize);
    auto const image_stride = properties.imageDescriptorSize;
    auto const resource_limit = properties.maxResourceHeapSize;
    auto const buffer_stride = properties.bufferDescriptorSize;
    if (buffer_count > (resource_limit - image_offset) / buffer_stride)
        throw Error("DescriptorHeap: {} required buffer slots exceed resource heap limit {} bytes",
                    buffer_count, resource_limit);

    // Leave room for every required buffer, including alignment after the image partition.
    auto const image_end_limit =
        (resource_limit - buffer_count * buffer_stride) / buffer_stride * buffer_stride;
    auto const image_capacity =
        image_end_limit >= image_offset ? (image_end_limit - image_offset) / image_stride : 0;
    if (image_end_limit < image_offset || image_count > image_capacity)
        throw Error("DescriptorHeap: {} required image slots and {} buffer slots exceed resource "
                    "heap limit {} bytes",
                    image_count, buffer_count, resource_limit);
    auto const images = std::min(std::max(initial_capacity, image_count), image_capacity);
    auto const buffer_offset =
        aligned_offset(image_offset + images * image_stride, buffer_stride, resource_limit);
    auto const buffers = std::min(std::max(initial_capacity, buffer_count),
                                  (resource_limit - buffer_offset) / buffer_stride);
    return {.samplers = std::min(initial_capacity, sampler_capacity),
            .images = images,
            .buffers = buffers};
}

} // namespace lc1
