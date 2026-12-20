#pragma once

#include <cstdint>
#include <vulkan/vulkan.hpp>

struct GLFWwindow;

namespace viewer::vulkan {
using Stage = vk::PipelineStageFlagBits;
using Access = vk::AccessFlagBits;
using Layout = vk::ImageLayout;
using Aspect = vk::ImageAspectFlagBits;
using ImageUse = vk::ImageUsageFlagBits;
using BufferUse = vk::BufferUsageFlagBits;

struct Buffer {
    vk::UniqueDeviceMemory memory;
    vk::UniqueBuffer handle;
    vk::DeviceSize capacity;
    void write(vk::Device device, const void* src, vk::DeviceSize bytes) const;
};
struct Image {
    vk::UniqueDeviceMemory memory;
    vk::UniqueImage handle;
    vk::UniqueImageView view;
};

void transition(vk::CommandBuffer cb, vk::Image image, Aspect aspect, Layout from, Layout to,
                vk::PipelineStageFlags source, vk::PipelineStageFlags target,
                vk::AccessFlags sourceAccess, vk::AccessFlags targetAccess,
                std::uint32_t mip = 0, std::uint32_t levels = 1);

struct Device {
    vk::UniqueInstance instance;
    vk::UniqueSurfaceKHR surface;
    vk::PhysicalDevice gpu;
    std::uint32_t family = 0;
    vk::UniqueDevice logical;
    vk::Queue queue;
    vk::UniqueCommandPool pool;
    bool coarse = false;
    std::uint32_t maxIndirect = 0;
    static constexpr vk::Format depthFormat = vk::Format::eD32Sfloat;

    Device(GLFWwindow* window, bool allowSoftware, bool requestCoarse);
    Buffer buffer(vk::DeviceSize size, vk::BufferUsageFlags usage, const void* data = nullptr) const;
    vk::UniqueImageView view(vk::Image image, vk::Format format, Aspect aspect, std::uint32_t levels = 1) const;
    Image image(vk::Extent2D size, vk::Format format, vk::ImageUsageFlags use, std::uint32_t levels = 1) const;
    Image texture(int width, int height, const void* pixels, bool srgb) const;
    vk::UniqueCommandBuffer commands() const;
private:
    vk::UniqueDeviceMemory allocate(vk::MemoryRequirements needs, vk::MemoryPropertyFlags flags) const;
};
} // namespace viewer::vulkan
