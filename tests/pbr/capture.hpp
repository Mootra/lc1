#pragma once

#include "lc1/scene/camera.hpp"
#include "lc1/vk/core/device.hpp"
#include "lc1/vk/render/renderer.hpp"
#include "support/check.hpp"
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace tests::pbr {
struct Capture {
    vk::Extent2D extent;
    std::vector<std::uint8_t> output;
    std::vector<glm::vec4> hdr;

    glm::vec3 center() const { return hdr[(extent.height / 2) * extent.width + extent.width / 2]; }
};

Capture
capture(lc1::Device const &device, lc1::Renderer &renderer, lc1::FrameResources &frame,
        lc1::scene::FpsCamera &camera, lc1::scene::Scene const &scene,
        vk::Extent2D extent = {.width = 65, .height = 65}, lc1::OutputSettings settings = {},
        vk::Format format = vk::Format::eR8G8B8A8Unorm, lc1::TextFrameInput text = {},
        double *gpu_ms = nullptr,
        std::function<void(lc1::CommandBuffer &, lc1::GpuImage const &)> const &overlay = {},
        double *cpu_ms = nullptr);
Capture capture(lc1::Device const &device, lc1::Renderer &renderer, lc1::FrameResources &frame,
                lc1::scene::FpsCamera &camera, std::span<lc1::scene::Light const> lights,
                std::span<lc1::scene::Model const> draws,
                vk::Extent2D extent = {.width = 65, .height = 65},
                lc1::OutputSettings settings = {}, vk::Format format = vk::Format::eR8G8B8A8Unorm,
                lc1::TextFrameInput text = {});

void save_capture(Capture const &result, std::string const &path);
void check_tone_map(Capture const &result, float exposure, bool encoded);
void near(float actual, float expected, std::string const &message, float tolerance = 0.003F);

void rejects(auto &&operation, std::string const &message)
{
    bool rejected = false;
    try {
        operation();
    }
    catch (lc1::Error const &) {
        rejected = true;
    }
    check(rejected, message);
}
} // namespace tests::pbr
