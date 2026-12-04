#include "lc1/vk/render/descriptor-heap-capacity.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool condition, char const *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void verify(vk::PhysicalDeviceDescriptorHeapPropertiesEXT const &properties,
            lc1::FrameDescriptorHeapCapacities capacities, vk::DeviceSize images,
            vk::DeviceSize buffers)
{
    auto const align = [](vk::DeviceSize value, vk::DeviceSize alignment) {
        return (value + alignment - 1) / alignment * alignment;
    };
    auto const sampler_end =
        align(properties.minSamplerHeapReservedRange, properties.samplerDescriptorSize) +
        capacities.samplers * properties.samplerDescriptorSize;
    auto const image_end =
        align(properties.minResourceHeapReservedRange, properties.imageDescriptorSize) +
        capacities.images * properties.imageDescriptorSize;
    auto const buffer_end = align(image_end, properties.bufferDescriptorSize) +
                            capacities.buffers * properties.bufferDescriptorSize;
    check(std::max(sampler_end, properties.samplerHeapAlignment) <= properties.maxSamplerHeapSize,
          "sampler allocation exceeds the device limit");
    check(std::max(buffer_end, properties.resourceHeapAlignment) <= properties.maxResourceHeapSize,
          "combined resource allocation exceeds the device limit");
    check(capacities.images >= images && capacities.buffers >= buffers,
          "required frame descriptors must fit without truncation");
}

void rejects(vk::PhysicalDeviceDescriptorHeapPropertiesEXT const &properties, vk::DeviceSize images,
             vk::DeviceSize buffers)
{
    try {
        (void)lc1::frame_descriptor_heap_capacities(properties, images, buffers);
    }
    catch (lc1::Error const &) {
        return;
    }
    throw std::runtime_error("impossible heap layout was accepted");
}
} // namespace

int main()
{
    try {
        vk::PhysicalDeviceDescriptorHeapPropertiesEXT properties{};
        properties.samplerDescriptorSize = 16;
        properties.imageDescriptorSize = 32;
        properties.bufferDescriptorSize = 64;
        properties.samplerHeapAlignment = 64;
        properties.resourceHeapAlignment = 64;
        properties.minSamplerHeapReservedRange = 17;
        properties.minResourceHeapReservedRange = 17;
        properties.maxSamplerHeapSize = 95;
        properties.maxResourceHeapSize = 230;
        auto capacities = lc1::frame_descriptor_heap_capacities(properties, 3, 1);
        verify(properties, capacities, 3, 1);
        check(capacities.samplers == 3 && capacities.images == 3 && capacities.buffers == 1,
              "tight heaps must account for reservation, alignment and trailing partial slots");
        rejects(properties, 4, 1);
        rejects(properties, 3, 2);
        rejects(properties, 0, std::numeric_limits<vk::DeviceSize>::max());
        rejects(properties, std::numeric_limits<vk::DeviceSize>::max(), 0);

        properties.imageDescriptorSize = 64;
        properties.bufferDescriptorSize = 16;
        capacities = lc1::frame_descriptor_heap_capacities(properties, 2, 2);
        verify(properties, capacities, 2, 2);
        rejects(properties, 3, 2);
        properties.imageDescriptorSize = 32;
        properties.bufferDescriptorSize = 64;

        properties.maxSamplerHeapSize = 1024 * 1024;
        properties.maxResourceHeapSize = 64 * 1024 * 1024;
        capacities = lc1::frame_descriptor_heap_capacities(properties, 10, 10);
        verify(properties, capacities, 10, 10);
        check(capacities.samplers > 10 && capacities.images > 10 && capacities.buffers > 10,
              "roomy heaps should reserve headroom beyond current frame demand");
        auto const larger_images = capacities.images + 1;
        auto const larger_buffers = capacities.buffers + 1;
        verify(properties,
               lc1::frame_descriptor_heap_capacities(properties, larger_images, larger_buffers),
               larger_images, larger_buffers);

        // Buffer headroom must yield to the required image partition on a smaller device.
        properties.maxResourceHeapSize = 4096;
        verify(properties, lc1::frame_descriptor_heap_capacities(properties, 100, 10), 100, 10);
        properties.bufferDescriptorSize = 0;
        rejects(properties, 1, 1);
        properties.bufferDescriptorSize = 64;
        properties.minResourceHeapReservedRange = properties.maxResourceHeapSize + 1;
        rejects(properties, 1, 1);
        std::cout << "PASS: fixed initial heap capacities respect shared device limits\n";
    }
    catch (std::exception const &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
