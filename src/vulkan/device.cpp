#include "device.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>

namespace viewer::vulkan {
namespace {
bool extension(vk::PhysicalDevice gpu, const char* name) {
    for (const auto& ext : gpu.enumerateDeviceExtensionProperties())
        if (!std::strcmp(ext.extensionName, name)) return true;
    return false;
}

bool supportsCoarse(vk::Instance instance, vk::PhysicalDevice gpu) {
    if (!extension(gpu, VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME)) return false;
    const auto features = gpu.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceFragmentShadingRateFeaturesKHR>();
    if (!features.get<vk::PhysicalDeviceFragmentShadingRateFeaturesKHR>().pipelineFragmentShadingRate) return false;
    const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR>(
        instance.getProcAddr("vkGetPhysicalDeviceFragmentShadingRatesKHR"));
    std::uint32_t count = 0;
    if (!query || query(gpu, &count, nullptr) != VK_SUCCESS) return false;
    std::vector<VkPhysicalDeviceFragmentShadingRateKHR> rates(count);
    for (auto& rate : rates) rate.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR;
    if (query(gpu, &count, rates.data()) != VK_SUCCESS) return false;
    return std::any_of(rates.begin(), rates.end(), [](const auto& rate) {
        return rate.fragmentSize.width == 2 && rate.fragmentSize.height == 2 &&
               (rate.sampleCounts & VK_SAMPLE_COUNT_1_BIT);
    });
}
} // namespace

Device::Device(GLFWwindow* window, bool allowSoftware, bool requestCoarse) {
    std::uint32_t count = 0;
    const auto required = glfwGetRequiredInstanceExtensions(&count);
    if (!required) throw std::runtime_error("GLFW found no Vulkan presentation support");
    vk::ApplicationInfo app("Godollo viewer", 1, nullptr, 0, VK_API_VERSION_1_3);
    instance = vk::createInstanceUnique(vk::InstanceCreateInfo({}, &app, 0, nullptr, count, required));
    VkSurfaceKHR raw{};
    if (glfwCreateWindowSurface(*instance, window, nullptr, &raw) != VK_SUCCESS)
        throw std::runtime_error("Cannot create the Vulkan window surface");
    surface = vk::UniqueSurfaceKHR(raw, *instance);
    for (auto candidate : instance->enumeratePhysicalDevices()) {
        const auto info = candidate.getProperties();
        const bool software = info.deviceType == vk::PhysicalDeviceType::eCpu;
        if (info.apiVersion < VK_API_VERSION_1_3 || (software && (!allowSoftware || gpu)) ||
            !extension(candidate, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
        const auto features = candidate.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan13Features>();
        if (!features.get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering) continue;
        const auto depth = candidate.getFormatProperties(depthFormat).optimalTilingFeatures;
        if (!(depth & vk::FormatFeatureFlagBits::eDepthStencilAttachment) ||
            !(depth & vk::FormatFeatureFlagBits::eSampledImage)) continue;
        const auto families = candidate.getQueueFamilyProperties();
        for (std::uint32_t i=0; i<families.size(); ++i) {
            if (!(families[i].queueFlags & vk::QueueFlagBits::eGraphics) ||
                !candidate.getSurfaceSupportKHR(i, *surface)) continue;
            gpu = candidate;
            family = i;
            break;
        }
        if (gpu && !software && gpu == candidate) break;
    }
    if (!gpu) throw std::runtime_error("No suitable Vulkan 1.3 graphics and presentation device. Try --renderer opengl.");
    const auto available = gpu.getFeatures();
    const auto info = gpu.getProperties();
    vk::PhysicalDeviceFeatures features;
    if (available.multiDrawIndirect && available.drawIndirectFirstInstance) {
        maxIndirect = info.limits.maxDrawIndirectCount;
        features.multiDrawIndirect = features.drawIndirectFirstInstance = true;
    }
    const float priority = 1;
    vk::DeviceQueueCreateInfo queues({},family,1,&priority);
    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    vk::PhysicalDeviceVulkan13Features core;
    core.dynamicRendering = true;
    vk::PhysicalDeviceFragmentShadingRateFeaturesKHR rate;
    coarse = requestCoarse && supportsCoarse(*instance,gpu);
    if (coarse) {
        extensions.push_back(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME);
        rate.pipelineFragmentShadingRate = true;
        core.pNext = &rate;
    }
    vk::DeviceCreateInfo create({},1,&queues,0,nullptr,static_cast<std::uint32_t>(extensions.size()),
                                extensions.data(),&features,&core);
    logical = gpu.createDeviceUnique(create);
    queue = logical->getQueue(family,0);
    pool = logical->createCommandPoolUnique({vk::CommandPoolCreateFlagBits::eResetCommandBuffer,family});
    std::cout << "Vulkan " << VK_VERSION_MAJOR(info.apiVersion) << '.' << VK_VERSION_MINOR(info.apiVersion)
              << " on " << info.deviceName << ". Terrain shading rate " << (coarse ? "2x2" : "1x1")
              << (requestCoarse && !coarse ? " (2x2 unavailable)" : "") << '\n';
}

vk::UniqueDeviceMemory Device::allocate(vk::MemoryRequirements needs, vk::MemoryPropertyFlags flags) const {
    const auto memory = gpu.getMemoryProperties();
    for (std::uint32_t i=0; i<memory.memoryTypeCount; ++i) {
        if ((needs.memoryTypeBits & (1u<<i)) && (memory.memoryTypes[i].propertyFlags & flags) == flags)
            return logical->allocateMemoryUnique({needs.size,i});
    }
    throw std::runtime_error("No compatible Vulkan memory type");
}

void Buffer::write(vk::Device device, const void* src, vk::DeviceSize bytes) const {
    if (bytes > capacity) throw std::logic_error("Vulkan upload exceeds buffer size");
    if (!bytes) return;
    auto* dst = device.mapMemory(*memory,0,bytes);
    std::memcpy(dst,src,bytes);
    device.unmapMemory(*memory);
}

Buffer Device::buffer(vk::DeviceSize size, vk::BufferUsageFlags usage, const void* data) const {
    Buffer out;
    out.capacity = std::max<vk::DeviceSize>(size, 4);
    out.handle = logical->createBufferUnique({{},out.capacity,usage});
    using Memory = vk::MemoryPropertyFlagBits;
    out.memory = allocate(logical->getBufferMemoryRequirements(*out.handle), Memory::eHostVisible | Memory::eHostCoherent);
    logical->bindBufferMemory(*out.handle,*out.memory,0);
    if (data) out.write(*logical,data,size);
    return out;
}

vk::UniqueImageView Device::view(vk::Image image, vk::Format format, Aspect aspect, std::uint32_t levels) const {
    return logical->createImageViewUnique({{},image,vk::ImageViewType::e2D,format,{},{aspect,0,levels,0,1}});
}

Image Device::image(vk::Extent2D size, vk::Format format, vk::ImageUsageFlags use, std::uint32_t levels) const {
    Image out;
    out.handle = logical->createImageUnique({{},vk::ImageType::e2D,format,{size.width,size.height,1},levels,1,
        vk::SampleCountFlagBits::e1,vk::ImageTiling::eOptimal,use});
    out.memory = allocate(logical->getImageMemoryRequirements(*out.handle),vk::MemoryPropertyFlagBits::eDeviceLocal);
    logical->bindImageMemory(*out.handle,*out.memory,0);
    out.view = view(*out.handle,format,format == depthFormat ? Aspect::eDepth : Aspect::eColor,levels);
    return out;
}

vk::UniqueCommandBuffer Device::commands() const {
    auto list = logical->allocateCommandBuffersUnique({*pool,vk::CommandBufferLevel::ePrimary,1});
    return std::move(list.front());
}

void transition(vk::CommandBuffer cb, vk::Image image, Aspect aspect, Layout from, Layout to,
                vk::PipelineStageFlags source, vk::PipelineStageFlags target, vk::AccessFlags sourceAccess,
                vk::AccessFlags targetAccess, std::uint32_t mip, std::uint32_t levels) {
    vk::ImageMemoryBarrier barrier(sourceAccess,targetAccess,from,to,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                                   image,{aspect,mip,levels,0,1});
    cb.pipelineBarrier(source,target,{},{},{},barrier);
}

Image Device::texture(int width, int height, const void* pixels, bool srgb) const {
    if (width <= 0 || height <= 0 || !pixels) throw std::runtime_error("Invalid Vulkan texture");
    const auto format = srgb ? vk::Format::eR8G8B8A8Srgb : vk::Format::eR8G8B8A8Unorm;
    const auto levels = 1u + static_cast<unsigned>(std::log2(std::max(width,height)));
    const vk::Extent2D size(static_cast<unsigned>(width),static_cast<unsigned>(height));
    auto out = image(size,format,ImageUse::eTransferDst|ImageUse::eTransferSrc|ImageUse::eSampled,levels);
    auto staging = buffer(vk::DeviceSize(width)*height*4,BufferUse::eTransferSrc,pixels);
    auto cmd = commands();
    const auto dst = *out.handle;
    cmd->begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    transition(*cmd,dst,Aspect::eColor,Layout::eUndefined,Layout::eTransferDstOptimal,
               Stage::eTopOfPipe,Stage::eTransfer,{},Access::eTransferWrite,0,levels);
    const vk::BufferImageCopy copy(0,0,0,{Aspect::eColor,0,0,1},{},{size.width,size.height,1});
    cmd->copyBufferToImage(*staging.handle,dst,Layout::eTransferDstOptimal,copy);
    for (unsigned i=1; i<levels; ++i) {
        transition(*cmd,dst,Aspect::eColor,Layout::eTransferDstOptimal,Layout::eTransferSrcOptimal,
                   Stage::eTransfer,Stage::eTransfer,Access::eTransferWrite,Access::eTransferRead,i-1);
        vk::ImageBlit blit;
        blit.srcSubresource = vk::ImageSubresourceLayers(Aspect::eColor,i-1,0,1);
        blit.dstSubresource = vk::ImageSubresourceLayers(Aspect::eColor,i,0,1);
        blit.srcOffsets[1] = vk::Offset3D(width,height,1);
        width = std::max(width/2,1);
        height = std::max(height/2,1);
        blit.dstOffsets[1] = vk::Offset3D(width,height,1);
        cmd->blitImage(dst,Layout::eTransferSrcOptimal,dst,Layout::eTransferDstOptimal,blit,vk::Filter::eLinear);
    }
    if (levels > 1)
        transition(*cmd,dst,Aspect::eColor,Layout::eTransferSrcOptimal,Layout::eShaderReadOnlyOptimal,
                   Stage::eTransfer,Stage::eFragmentShader,Access::eTransferRead,Access::eShaderRead,0,levels-1);
    transition(*cmd,dst,Aspect::eColor,Layout::eTransferDstOptimal,Layout::eShaderReadOnlyOptimal,
               Stage::eTransfer,Stage::eFragmentShader,Access::eTransferWrite,Access::eShaderRead,levels-1);
    cmd->end();
    queue.submit(vk::SubmitInfo({}, {}, *cmd),{});
    queue.waitIdle();
    return out;
}
} // namespace viewer::vulkan
