#include "lc1/vk/resources/command-buffer.hpp"
#include "lc1/vk/core/device.hpp"
#include <format>
#include <limits>
#include <spdlog/spdlog.h>

namespace lc1 {

CommandBuffer::CommandBuffer(vk::raii::CommandBuffer &&handle) : handle_(std::move(handle))
{
}

vk::raii::CommandBuffer &CommandBuffer::raii()
{
    return handle_;
}

void CommandBuffer::begin(vk::CommandBufferUsageFlags usage)
{
    handle_.begin(vk::CommandBufferBeginInfo{
        .flags = usage,
    });
    if (*timing_pool_) {
        timings_.clear();
        timing_context_.clear();
        timings_truncated_ = false;
        handle_.resetQueryPool(*timing_pool_, 0, max_timing_regions * 2);
        begin_timing("frame");
    }
}

void CommandBuffer::end()
{
    end_timing(0);
    handle_.end();
}

void CommandBuffer::enable_timings(Device const &device)
{
    auto const bits =
        device.raii_physical().getQueueFamilyProperties()[device.queue_family()].timestampValidBits;
    if (bits == 0) {
        spdlog::warn("[gpu] queue does not support timestamps");
        return;
    }
    timestamp_period_ = device.raii_physical().getProperties().limits.timestampPeriod;
    timestamp_mask_ =
        bits == 64 ? std::numeric_limits<std::uint64_t>::max() : (std::uint64_t{1} << bits) - 1;
    timing_pool_ = device.raii().createQueryPool(
        {.queryType = vk::QueryType::eTimestamp, .queryCount = max_timing_regions * 2});
    timings_.reserve(max_timing_regions);
}

void CommandBuffer::timing_context(std::string_view context)
{
    if (*timing_pool_)
        timing_context_ = context;
}

std::uint32_t CommandBuffer::begin_timing(std::string_view name)
{
    if (!*timing_pool_)
        return max_timing_regions;
    if (timings_.size() == max_timing_regions) {
        timings_truncated_ = true;
        return max_timing_regions;
    }
    auto const index = static_cast<std::uint32_t>(timings_.size());
    timings_.push_back({.name = timing_context_.empty()
                                    ? std::string(name)
                                    : std::format("{}/{}", timing_context_, name),
                        .started = std::chrono::steady_clock::now()});
    handle_.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, *timing_pool_, index * 2);
    return index;
}

void CommandBuffer::end_timing(std::uint32_t region)
{
    if (!*timing_pool_ || region >= timings_.size())
        return;
    handle_.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, *timing_pool_,
                            region * 2 + 1);
    timings_[region].cpu_ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - timings_[region].started)
                                  .count();
}

void CommandBuffer::log_timings(std::uint32_t slot, std::uint64_t submission, double wait_ms)
{
    if (timings_.empty() || !spdlog::should_log(spdlog::level::debug))
        return;
    auto const count = static_cast<std::uint32_t>(timings_.size() * 2);
    auto const result =
        timing_pool_.getResults<std::uint64_t>(0, count, count * sizeof(std::uint64_t),
                                               sizeof(std::uint64_t), vk::QueryResultFlagBits::e64);
    if (result.result != vk::Result::eSuccess) {
        spdlog::warn("[gpu] timing results unavailable: slot={} submission={} result={}", slot,
                     submission, result_string(result.result));
        return;
    }
    std::string details;
    for (std::size_t i = 0; i < timings_.size(); ++i) {
        auto const ticks = (result.value[i * 2 + 1] - result.value[i * 2]) & timestamp_mask_;
        details += std::format(" [{} gpu={:.2f} cpu={:.2f}]", timings_[i].name,
                               static_cast<double>(ticks) * timestamp_period_ / 1'000'000.0,
                               timings_[i].cpu_ms);
    }
    spdlog::debug("[gpu] slot={} submission={} fence_wait_ms={:.2f} unit=ms truncated={}{}", slot,
                  submission, wait_ms, timings_truncated_, details);
}

void CommandBuffer::reset()
{
    handle_.reset({});
    bound_heap_ = nullptr;
}

void CommandBuffer::bind_descriptor_heap(DescriptorHeap const &heap)
{
    if (bound_heap_ != &heap) {
        heap.bind_to_command_buffer(*this);
        bound_heap_ = &heap;
    }
}

void CommandBuffer::bind_shaders(std::span<vk::ShaderStageFlagBits const> stages,
                                 std::span<vk::ShaderEXT const> shaders)
{
    if (stages.size() != shaders.size())
        throw Error("CommandBuffer::bind_shaders: stage and shader counts differ");
    handle_.bindShadersEXT(stages, shaders);
}

} // namespace lc1
