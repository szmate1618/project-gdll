#include "renderer.hpp"
#include "device.hpp"
#include "scene.hpp"
#include "ground_texture.hpp"
#include "sun_lighting.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>

namespace viewer::vulkan {
namespace {
constexpr unsigned frameCount = 2;

struct Uniforms {
    glm::mat4 viewProjection, inverseViewProjection, lightProjection;
    glm::vec4 eye, sunlight, sunColor, ambient, settings;
};
static_assert(sizeof(Uniforms) == 17 * sizeof(glm::vec4));

struct Frame {
    vk::UniqueFence fence;
    vk::UniqueSemaphore available;
    vk::UniqueCommandBuffer commands;
    Buffer uniforms;
    std::optional<Buffer> instances, indirect;
    std::optional<vk::DeviceSize> receiverOffset;
    Image shadow;
    vk::DescriptorSet set;
    vk::UniqueQueryPool sunQueries;
    bool sunPending = false;
};

// Each pair belongs to a frame slot. Read only after its existing fence
// or the end of a profiling interval, never by waiting on a query.
struct SunProfile {
    std::uint64_t validBits = 0;
    double msPerTick = 0, milliseconds = 0;
    std::size_t samples = 0;

    void enable(const Device& context, std::array<Frame,frameCount>& frames) {
        const auto bits = context.gpu.getQueueFamilyProperties()[context.family].timestampValidBits;
        msPerTick = context.gpu.getProperties().limits.timestampPeriod * 1e-6;
        if (!bits || !msPerTick) return;
        validBits = UINT64_MAX >> (64-bits);
        for (auto& frame : frames)
            frame.sunQueries = context.logical->createQueryPoolUnique({{},vk::QueryType::eTimestamp,2});
    }

    void collect(vk::Device device, Frame& frame) {
        if (!frame.sunPending) return;
        std::uint64_t times[2];
        const auto result = device.getQueryPoolResults(*frame.sunQueries,0,2,sizeof(times),times,
                                                       sizeof(times[0]),vk::QueryResultFlagBits::e64);
        if (result != vk::Result::eSuccess) throw std::runtime_error("Missing Vulkan sun timestamps");
        milliseconds += ((times[1]-times[0]) & validBits) * msPerTick;
        ++samples;
        frame.sunPending = false;
    }
};

struct Target {
    vk::Image image;
    vk::UniqueImageView view;
    // The presentation engine may still be using this semaphore after the
    // submit fence fires. Reuse it only after reacquiring the same image.
    vk::UniqueSemaphore finished;
};
struct Swapchain {
    vk::UniqueSwapchainKHR handle;
    vk::Extent2D extent;
    std::vector<Target> targets;
    std::array<Image,frameCount> depth;
};

vk::UniqueShaderModule shader(vk::Device device, const std::string& name) {
    auto path = std::filesystem::path(VIEWER_VK_SHADER_DIR)/(name + ".spv");
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto bytes = file.tellg();
    if (bytes <= 0 || bytes % 4) throw std::runtime_error("Missing or invalid Vulkan shader " + path.string());
    std::vector<std::uint32_t> code(bytes/4);
    if (!file.seekg(0).read(reinterpret_cast<char*>(code.data()),bytes))
        throw std::runtime_error("Cannot read Vulkan shader " + path.string());
    return device.createShaderModuleUnique({{},code.size()*4,code.data()});
}
} // namespace

struct Renderer::Impl {
    GLFWwindow* window;
    const Options options;
    Device context;
    vk::Device device;
    vk::SurfaceFormatKHR format;
    std::optional<Swapchain> swapchain;
    std::size_t current = 0;
    bool resized = true;
    std::optional<Scene> scene;
    View cameraView, shadowView;
    std::optional<SunReceiverRegion> receivers;
    Buffer vertices, indices;
    std::vector<Image> textures;
    vk::UniqueSampler linear, nearest, shadowSampler;
    std::array<Frame,frameCount> frames;
    SunProfile sunProfile;
    vk::UniqueDescriptorSetLayout frameLayout, materialLayout;
    vk::UniqueDescriptorPool descriptors;
    std::vector<vk::DescriptorSet> materials;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline opaque, terrain, blend, shadow, receiverMask, sky;
    std::vector<vk::DrawIndexedIndirectCommand> indirect;

    Impl(GLFWwindow* window, const Model& model, const TreeLayer* trees,
         const ForestLayer* forests, const Options& options);
    ~Impl() {
        // The application also waits on normal exit. Cover interrupted frames
        // and ensure RAII destruction never drops a resource still in flight.
        if (device) vkDeviceWaitIdle(device);
    }
    void setupResources(const Geometry& geometry);
    vk::UniquePipeline pipeline(const std::string& shaderName, bool transparent = false, bool coarse = false);
    bool resize(int width, int height);
    void upload(Frame& frame, const Camera& camera);
    void render(Frame& frame, const Target& target, bool light);
    bool draw(const Camera& camera, bool capture);
};

Renderer::Impl::Impl(GLFWwindow* w, const Model& model, const TreeLayer* trees,
                     const ForestLayer* forests, const Options& config)
    : window(w), options(config), context(w, config.allowSoftware, config.coarseTerrain),
      device(*context.logical) {
    const auto formats = context.gpu.getSurfaceFormatsKHR(*context.surface);
    for (auto wanted : {vk::Format::eB8G8R8A8Srgb, vk::Format::eR8G8B8A8Srgb,
                        vk::Format::eB8G8R8A8Unorm, vk::Format::eR8G8B8A8Unorm}) {
        for (auto candidate : formats)
            if (candidate.format == wanted && candidate.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear)
                format = candidate;
        if (format.format != vk::Format::eUndefined) break;
    }
    if (format.format == vk::Format::eUndefined) throw std::runtime_error("No supported Vulkan window format");
    {
        Geometry geometry;
        scene.emplace(geometry,model,trees,forests,options);
        setupResources(geometry);
    }
    const vk::DescriptorSetLayout sets[]{*frameLayout,*materialLayout};
    layout = device.createPipelineLayoutUnique({{},2,sets});
    opaque = pipeline("scene");
    if (context.coarse) terrain = pipeline("scene",false,true);
    blend = pipeline("scene",true);
    if (options.shadowSize) shadow = pipeline("shadow");
    if (shadow && options.profile) sunProfile.enable(context,frames);
    if (shadow && options.sunReceiverCulling && options.treeShadows) receiverMask = pipeline("receiver");
    if (options.sky) sky = pipeline("sky");
}

void Renderer::Impl::setupResources(const Geometry& geometry) {
    vertices = context.buffer(geometry.vertices.size()*sizeof(Vertex), BufferUse::eVertexBuffer, geometry.vertices.data());
    indices = context.buffer(geometry.indices.size()*sizeof(std::uint32_t), BufferUse::eIndexBuffer, geometry.indices.data());
    const auto count = static_cast<std::uint32_t>(geometry.images.size());
    const auto fragment = vk::ShaderStageFlagBits::eFragment;
    const auto sampler = vk::DescriptorType::eCombinedImageSampler;
    const auto uniform = vk::DescriptorType::eUniformBuffer;
    const vk::DescriptorSetLayoutBinding bindings[]{
        {0,uniform,1,fragment | vk::ShaderStageFlagBits::eVertex}, {1,sampler,1,fragment}, {2,sampler,1,fragment}
    };
    frameLayout = device.createDescriptorSetLayoutUnique({{},3,bindings});
    const vk::DescriptorSetLayoutBinding material(0,sampler,1,fragment);
    materialLayout = device.createDescriptorSetLayoutUnique({{},1,&material});
    const vk::DescriptorPoolSize sizes[]{{uniform,frameCount},{sampler,count+2*frameCount}};
    descriptors = device.createDescriptorPoolUnique({{},count+frameCount,2,sizes});
    std::vector<vk::DescriptorSetLayout> layouts(count,*materialLayout);
    materials = device.allocateDescriptorSets({*descriptors,count,layouts.data()});

    vk::SamplerCreateInfo filtering;
    filtering.magFilter = filtering.minFilter = vk::Filter::eLinear;
    filtering.mipmapMode = vk::SamplerMipmapMode::eLinear;
    filtering.maxLod = VK_LOD_CLAMP_NONE;
    linear = device.createSamplerUnique(filtering);
    filtering.magFilter = filtering.minFilter = vk::Filter::eNearest;
    filtering.mipmapMode = vk::SamplerMipmapMode::eNearest;
    filtering.addressModeU = filtering.addressModeV = vk::SamplerAddressMode::eClampToEdge;
    nearest = device.createSamplerUnique(filtering);
    filtering.addressModeU = filtering.addressModeV = vk::SamplerAddressMode::eClampToBorder;
    filtering.borderColor = vk::BorderColor::eFloatOpaqueWhite;
    filtering.compareEnable = true;
    filtering.compareOp = vk::CompareOp::eLessOrEqual;
    shadowSampler = device.createSamplerUnique(filtering);
    const auto bindImage = [&](vk::DescriptorSet set, unsigned binding, vk::Sampler filter, const Image& image) {
        const vk::DescriptorImageInfo info(filter,*image.view,Layout::eShaderReadOnlyOptimal);
        device.updateDescriptorSets(vk::WriteDescriptorSet(set,binding,0,1,sampler,&info),{});
    };
    for (unsigned i=0; i<count; ++i) {
        const auto src = geometry.images[i];
        if (!src.data) {
            const std::uint32_t white = 0xffffffffu;
            textures.push_back(context.texture(1,1,&white,false));
        } else {
            const auto& image = *src.data;
            if (image.rgba.size() != std::size_t(image.width)*image.height*4)
                throw std::runtime_error("Invalid source texture size");
            textures.push_back(context.texture(image.width,image.height,image.rgba.data(),true));
        }
        bindImage(materials[i],0,src.tree && options.nearestTrees ? *nearest : *linear,textures.back());
    }
    if (geometry.terrain) {
        const auto detail = makeGroundTexture(GroundSurface::Grass, VIEWER_SHADER_DIR);
        textures.push_back(context.texture(detail.size,detail.size,detail.pixels.data(),false));
    }
    const unsigned size = std::max(1u, options.shadowSize);
    if (size > context.gpu.getProperties().limits.maxImageDimension2D)
        throw std::runtime_error("Shadow map exceeds Vulkan device limits");
    for (auto& frame : frames) {
        frame.fence = device.createFenceUnique({vk::FenceCreateFlagBits::eSignaled});
        frame.available = device.createSemaphoreUnique({});
        frame.commands = context.commands();
        frame.uniforms = context.buffer(sizeof(Uniforms),BufferUse::eUniformBuffer);
        frame.shadow = context.image({size,size},Device::depthFormat,ImageUse::eDepthStencilAttachment|ImageUse::eSampled);
        frame.set = device.allocateDescriptorSets({*descriptors,1,&*frameLayout}).front();
        const vk::DescriptorBufferInfo info(*frame.uniforms.handle,0,sizeof(Uniforms));
        device.updateDescriptorSets(vk::WriteDescriptorSet(frame.set,0,0,1,uniform,nullptr,&info),{});
        bindImage(frame.set,1,*shadowSampler,frame.shadow);
        bindImage(frame.set,2,*linear,geometry.terrain ? textures.back() : textures.front());
    }
}

vk::UniquePipeline Renderer::Impl::pipeline(const std::string& name, bool transparent, bool coarse) {
    const bool mask = name == "receiver";
    const bool light = name == "shadow" || mask, background = name == "sky";
    const auto vertex = shader(device,name+".vert");
    const auto fragment = mask ? vk::UniqueShaderModule{} : shader(device,name+".frag");
    const vk::PipelineShaderStageCreateInfo stages[]{
        {{},vk::ShaderStageFlagBits::eVertex,*vertex,"main"},
        {{},vk::ShaderStageFlagBits::eFragment,fragment.get(),"main"}
    };
    const vk::VertexInputBindingDescription bindings[]{
        {0,sizeof(Vertex),vk::VertexInputRate::eVertex},{1,sizeof(Instance),vk::VertexInputRate::eInstance}
    };
    const auto vec3 = vk::Format::eR32G32B32Sfloat, vec4 = vk::Format::eR32G32B32A32Sfloat;
    const vk::VertexInputAttributeDescription attributes[]{
        {0,0,vec3,offsetof(Vertex,position)},{1,0,vec3,offsetof(Vertex,normal)},
        {2,0,vk::Format::eR32G32Sfloat,offsetof(Vertex,uv)},{3,0,vec4,offsetof(Vertex,color)},
        {4,1,vec4,0},{5,1,vec4,16},{6,1,vec4,32},{7,1,vec4,48},
        {8,1,vec4,offsetof(Instance,color)},{9,1,vec4,offsetof(Instance,material)},
        {10,1,vec4,offsetof(Instance,shade)}
    };
    const vk::VertexInputBindingDescription position(0,sizeof(glm::vec2),vk::VertexInputRate::eVertex);
    const vk::VertexInputAttributeDescription xy(0,0,vk::Format::eR32G32Sfloat,0);
    vk::PipelineVertexInputStateCreateInfo inputs;
    if (mask) inputs.setVertexBindingDescriptions(position).setVertexAttributeDescriptions(xy);
    else if (!background) inputs.setVertexBindingDescriptions(bindings).setVertexAttributeDescriptions(attributes);
    const vk::PipelineInputAssemblyStateCreateInfo assembly({},mask ? vk::PrimitiveTopology::eTriangleFan
                                                                  : vk::PrimitiveTopology::eTriangleList);
    const vk::PipelineViewportStateCreateInfo viewport({},1,nullptr,1,nullptr);
    vk::PipelineRasterizationStateCreateInfo raster;
    raster.lineWidth = 1;
    // Same caster bias as the OpenGL sun pass. Slope matters on grazing walls.
    raster.depthBiasEnable = light && !mask;
    raster.depthBiasSlopeFactor = 1.5f;
    raster.depthBiasConstantFactor = 2.f;
    const vk::PipelineMultisampleStateCreateInfo samples;
    vk::PipelineDepthStencilStateCreateInfo depth;
    depth.depthTestEnable = !background;
    depth.depthWriteEnable = !background && !transparent;
    depth.depthCompareOp = mask ? vk::CompareOp::eAlways : light ? vk::CompareOp::eLess : vk::CompareOp::eGreaterOrEqual;
    vk::PipelineColorBlendAttachmentState color;
    color.colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                           vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
    color.blendEnable = transparent;
    color.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
    color.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    color.srcAlphaBlendFactor = vk::BlendFactor::eOne;
    color.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    vk::PipelineColorBlendStateCreateInfo colors;
    if (!light) colors.setAttachments(color);
    const vk::DynamicState states[]{vk::DynamicState::eViewport,vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic({},2,states);
    vk::PipelineRenderingCreateInfo rendering;
    if (!light) rendering.setColorAttachmentFormats(format.format);
    rendering.depthAttachmentFormat = Device::depthFormat;
    vk::PipelineFragmentShadingRateStateCreateInfoKHR rate;
    rate.fragmentSize = vk::Extent2D(2,2);
    if (coarse) rendering.pNext = &rate;
    vk::GraphicsPipelineCreateInfo info({},mask ? 1u : 2u,stages,&inputs,&assembly,nullptr,&viewport,&raster,
                                        &samples,&depth,&colors,&dynamic,*layout);
    info.pNext = &rendering;
    return device.createGraphicsPipelineUnique({},info).value;
}

bool Renderer::Impl::resize(int width, int height) {
    const auto caps = context.gpu.getSurfaceCapabilitiesKHR(*context.surface);
    auto extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent.width = std::clamp(unsigned(width),caps.minImageExtent.width,caps.maxImageExtent.width);
        extent.height = std::clamp(unsigned(height),caps.minImageExtent.height,caps.maxImageExtent.height);
    }
    if (!extent.width || !extent.height) return false;
    auto mode = vk::PresentModeKHR::eFifo;
    if (options.frames) {
        const auto modes = context.gpu.getSurfacePresentModesKHR(*context.surface);
        for (auto preferred : {vk::PresentModeKHR::eMailbox, vk::PresentModeKHR::eImmediate})
            if (std::find(modes.begin(),modes.end(),preferred) != modes.end()) mode = preferred;
    }
    auto count = caps.minImageCount+1;
    if (caps.maxImageCount) count = std::min(count,caps.maxImageCount);
    vk::ImageUsageFlags use = ImageUse::eColorAttachment;
    if (!options.screenshot.empty()) {
        if (!(caps.supportedUsageFlags & ImageUse::eTransferSrc))
            throw std::runtime_error("Vulkan window surface does not support screenshots");
        use |= ImageUse::eTransferSrc;
    }
    device.waitIdle();
    vk::SwapchainCreateInfoKHR info({},*context.surface,count,format.format,format.colorSpace,extent,
                                     1,use,vk::SharingMode::eExclusive,0,nullptr,caps.currentTransform,
                                     vk::CompositeAlphaFlagBitsKHR::eOpaque,mode,true);
    if (swapchain) info.oldSwapchain = *swapchain->handle;
    auto handle = device.createSwapchainKHRUnique(info);
    auto& next = swapchain.emplace();
    next.handle = std::move(handle);
    next.extent = extent;
    for (auto image : device.getSwapchainImagesKHR(*next.handle))
        next.targets.push_back({image,context.view(image,format.format,Aspect::eColor),device.createSemaphoreUnique({})});
    for (auto& depth : next.depth)
        depth = context.image(extent,Device::depthFormat,ImageUse::eDepthStencilAttachment);
    std::cout << "Vulkan framebuffer " << extent.width << "x" << extent.height << '\n';
    resized = false;
    return true;
}

void Renderer::Impl::upload(Frame& frame, const Camera& camera) {
    const auto extent = swapchain->extent;
    const auto aspect = float(extent.width)/extent.height;
    const auto eye = camera.position();
    const auto sun = SunLighting{};
    const auto direction = glm::normalize(sun.direction);
    const auto sunView = shadow ? sunShadowView(eye,direction,options.shadowSize) : SunShadowView{};
    const auto light = sunView.projectionView();
    if (shadow && options.sunReceiverCulling)
        receivers = sunReceiverRegion(sunView, options.shadowSize, eye, camera.view(), camera.projection(aspect));
    const auto vp = camera.projection(aspect,true)*camera.view();
    const bool manual = format.format == vk::Format::eB8G8R8A8Unorm || format.format == vk::Format::eR8G8B8A8Unorm;
    const float haze = options.haze ? 1.f-glm::smoothstep(300.f,1800.f,eye.y) : 0.f;
    const Uniforms uniforms{vp,glm::inverse(vp),light,{eye,1},{direction,0},{sun.color,1},{sun.skyAmbient,1},
        {shadow ? 1.f/options.shadowSize : 0.f, haze, manual ? 1.f : 0.f, sun.shadowDistance}};
    frame.uniforms.write(device,&uniforms,sizeof(uniforms));
    scene->prepare(camera,aspect,receivers ? receivers->query : light,cameraView,shadowView);

    // Reallocation is safe after the frame fence. The two passes share one
    // stream, with firstInstance relative to each pass's vertex binding.
    const auto ensure = [&](std::optional<Buffer>& out, std::size_t bytes, BufferUse usage) {
        if (!out || out->capacity < bytes)
            out.emplace(context.buffer(bytes + bytes/2, usage));
    };
    const auto a = cameraView.instances.size()*sizeof(Instance);
    const auto b = shadowView.instances.size()*sizeof(Instance);
    // Append the small receiver fan to the same fenced vertex upload.
    frame.receiverOffset.reset();
    if (receiverMask && receivers && SunReceiverRegion::useDepthMask(shadowView.visibleTrees,options.shadowSize))
        frame.receiverOffset = a+b;
    const auto fan = frame.receiverOffset ? sizeof(receivers->footprint) : 0;
    ensure(frame.instances,a+b+fan,BufferUse::eVertexBuffer);
    if (a+b+fan) {
        auto* dst = static_cast<std::uint8_t*>(device.mapMemory(*frame.instances->memory,0,a+b+fan));
        if (a) std::memcpy(dst,cameraView.instances.data(),a);
        if (b) std::memcpy(dst+a,shadowView.instances.data(),b);
        if (fan) std::memcpy(dst+a+b,receivers->footprint.data(),fan);
        device.unmapMemory(*frame.instances->memory);
    }
    if (!context.maxIndirect) return;
    indirect.clear();
    for (const auto* view : {&cameraView,&shadowView})
        for (const auto& draw : view->draws)
            indirect.emplace_back(draw.indexCount,draw.instanceCount,draw.firstIndex,0,draw.firstInstance);
    const auto bytes = indirect.size()*sizeof(indirect.front());
    ensure(frame.indirect,bytes,BufferUse::eIndirectBuffer);
    frame.indirect->write(device,indirect.data(),bytes);
}

void Renderer::Impl::render(Frame& frame, const Target& target, bool light) {
    const auto cb = *frame.commands;
    const auto& view = light ? shadowView : cameraView;
    const auto extent = light ? vk::Extent2D(options.shadowSize,options.shadowSize) : swapchain->extent;
    const auto& depth = light ? frame.shadow : swapchain->depth[current];
    const auto tests = Stage::eEarlyFragmentTests | Stage::eLateFragmentTests;
    // Discard the old contents, but order the transition after this slot's
    // previous depth store and any sampling of its shadow map.
    transition(cb,*depth.handle,Aspect::eDepth,Layout::eUndefined,Layout::eDepthStencilAttachmentOptimal,
               tests | Stage::eFragmentShader,tests,Access::eDepthStencilAttachmentWrite | Access::eShaderRead,
               Access::eDepthStencilAttachmentWrite | Access::eDepthStencilAttachmentRead);
    vk::RenderingAttachmentInfo z(*depth.view,Layout::eDepthStencilAttachmentOptimal);
    z.loadOp = vk::AttachmentLoadOp::eClear;
    z.storeOp = light ? vk::AttachmentStoreOp::eStore : vk::AttachmentStoreOp::eDontCare;
    const bool mask = light && frame.receiverOffset;
    z.clearValue = vk::ClearDepthStencilValue(light && !mask ? 1.f : 0.f,0);
    vk::RenderingInfo info({},vk::Rect2D({0,0},extent),1);
    info.pDepthAttachment = &z;
    vk::RenderingAttachmentInfo color;
    if (!light) {
        // Chain the layout transition to the acquire semaphore's wait stage.
        transition(cb,target.image,Aspect::eColor,Layout::eUndefined,Layout::eColorAttachmentOptimal,
                   Stage::eColorAttachmentOutput,Stage::eColorAttachmentOutput,{},Access::eColorAttachmentWrite);
        color.imageView = *target.view;
        color.imageLayout = Layout::eColorAttachmentOptimal;
        color.loadOp = vk::AttachmentLoadOp::eClear;
        color.storeOp = vk::AttachmentStoreOp::eStore;
        color.clearValue = vk::ClearColorValue(std::array<float,4>{.12f,.18f,.22f,1.f});
        info.setColorAttachments(color);
    }
    cb.beginRendering(info);
    const float h = float(extent.height);
    cb.setViewport(0,vk::Viewport(0,light ? 0.f : h,float(extent.width),light ? h : -h,0,1));
    // The light viewport has positive height, matching the receiver UVs.
    // Keep the full viewport and light matrix even for a cropped caster query.
    if (light && receivers) {
        const auto& r = receivers->scissor;
        cb.setScissor(0,vk::Rect2D({r.x,r.y},{unsigned(r.z),unsigned(r.w)}));
    } else cb.setScissor(0,vk::Rect2D({0,0},extent));
    const auto graphics = vk::PipelineBindPoint::eGraphics;
    if (mask) {
        // Only the receiver polygon starts at far depth. Outside, every
        // caster fails the normal less-than comparison against zero.
        cb.bindPipeline(graphics,*receiverMask);
        cb.bindVertexBuffers(0,*frame.instances->handle,*frame.receiverOffset);
        cb.draw(receivers->footprint.size(),1,0,0);
    }
    cb.bindDescriptorSets(graphics,*layout,0,frame.set,{});
    if (!light && sky) {
        cb.bindPipeline(graphics,*sky);
        cb.draw(3,1,0,0);
    }
    if (!view.draws.empty()) {
        const vk::Buffer buffers[]{*vertices.handle,*frame.instances->handle};
        const vk::DeviceSize offsets[]{0,light ? cameraView.instances.size()*sizeof(Instance) : 0};
        cb.bindVertexBuffers(0,buffers,offsets);
        cb.bindIndexBuffer(*indices.handle,0,vk::IndexType::eUint32);
    }
    const auto first = light ? cameraView.draws.size() : 0;
    vk::Pipeline bound;
    for (std::size_t i=0; i<view.draws.size();) {
        const auto& draw = view.draws[i];
        const auto pipeline = light ? *shadow : draw.pass == Pass::Blend ? *blend :
                              draw.pass == Pass::Terrain && terrain ? *terrain : *opaque;
        if (pipeline != bound) {
            cb.bindPipeline(graphics,pipeline);
            bound = pipeline;
        }
        cb.bindDescriptorSets(graphics,*layout,1,materials[draw.image],{});
        std::size_t end = i+1;
        while (end < view.draws.size() && view.draws[end].image == draw.image &&
               view.draws[end].pass == draw.pass && end-i < context.maxIndirect) ++end;
        if (end > i+1) {
            constexpr auto stride = sizeof(vk::DrawIndexedIndirectCommand);
            cb.drawIndexedIndirect(*frame.indirect->handle,(first+i)*stride,static_cast<unsigned>(end-i),stride);
        } else {
            cb.drawIndexed(draw.indexCount,draw.instanceCount,draw.firstIndex,0,draw.firstInstance);
        }
        i = end;
    }
    cb.endRendering();
    if (light)
        transition(cb,*depth.handle,Aspect::eDepth,Layout::eDepthStencilAttachmentOptimal,Layout::eShaderReadOnlyOptimal,
                   tests,Stage::eFragmentShader,Access::eDepthStencilAttachmentWrite,Access::eShaderRead);
}

namespace {
void save(vk::Device device, const Buffer& pixels, vk::Extent2D extent, vk::Format format,
          const std::filesystem::path& path) {
    std::ofstream file(path,std::ios::binary);
    if (!file) throw std::runtime_error("Cannot write screenshot " + path.string());
    file << "P6\n" << extent.width << ' ' << extent.height << "\n255\n";
    const bool bgra = format == vk::Format::eB8G8R8A8Srgb || format == vk::Format::eB8G8R8A8Unorm;
    std::vector<char> row(std::size_t(extent.width)*3);
    const auto* src = static_cast<const char*>(device.mapMemory(*pixels.memory,0,pixels.capacity));
    for (unsigned y=0; y<extent.height; ++y) {
        for (unsigned x=0; x<extent.width; ++x, src+=4) {
            row[x*3] = src[bgra ? 2 : 0];
            row[x*3+1] = src[1];
            row[x*3+2] = src[bgra ? 0 : 2];
        }
        file.write(row.data(),row.size());
    }
    device.unmapMemory(*pixels.memory);
    file.close();
    if (!file) throw std::runtime_error("Failed to write screenshot " + path.string());
    std::cout << "Screenshot: " << path << '\n';
}
} // namespace

bool Renderer::Impl::draw(const Camera& camera, bool capture) {
    int width, height;
    glfwGetFramebufferSize(window,&width,&height);
    if (width <= 0 || height <= 0) return false;
    if ((resized || swapchain->extent != vk::Extent2D(width,height)) && !resize(width,height)) return false;
    auto& frame = frames[current];
    const auto wait = [&] {
        if (device.waitForFences(*frame.fence,true,UINT64_MAX) != vk::Result::eSuccess)
            throw std::runtime_error("Vulkan frame did not complete");
    };
    wait();
    sunProfile.collect(device,frame);
    std::uint32_t image = 0;
    const auto result = device.acquireNextImageKHR(*swapchain->handle,UINT64_MAX,*frame.available,{},&image);
    if (result == vk::Result::eErrorOutOfDateKHR) {
        resized = true;
        return false;
    }
    resized = result == vk::Result::eSuboptimalKHR;
    if (!resized && result != vk::Result::eSuccess)
        throw std::runtime_error("Cannot acquire Vulkan image: " + vk::to_string(result));
    const auto& target = swapchain->targets.at(image);
    const auto cb = *frame.commands;
    cb.reset();
    upload(frame,camera);
    cb.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    if (shadow) {
        if (frame.sunQueries) {
            cb.resetQueryPool(*frame.sunQueries,0,2);
            cb.writeTimestamp(Stage::eBottomOfPipe,*frame.sunQueries,0);
        }
        render(frame,target,true);
        if (frame.sunQueries) {
            cb.writeTimestamp(Stage::eBottomOfPipe,*frame.sunQueries,1);
            frame.sunPending = true;
        }
    } else transition(cb,*frame.shadow.handle,Aspect::eDepth,Layout::eUndefined,Layout::eShaderReadOnlyOptimal,
                      Stage::eTopOfPipe,Stage::eFragmentShader,{},Access::eShaderRead);
    render(frame,target,false);
    std::optional<Buffer> pixels;
    if (capture) {
        const auto size = swapchain->extent;
        pixels.emplace(context.buffer(vk::DeviceSize(size.width)*size.height*4,BufferUse::eTransferDst));
        transition(cb,target.image,Aspect::eColor,Layout::eColorAttachmentOptimal,Layout::eTransferSrcOptimal,
                   Stage::eColorAttachmentOutput,Stage::eTransfer,Access::eColorAttachmentWrite,Access::eTransferRead);
        const vk::BufferImageCopy copy(0,0,0,{Aspect::eColor,0,0,1},{},{size.width,size.height,1});
        cb.copyImageToBuffer(target.image,Layout::eTransferSrcOptimal,*pixels->handle,copy);
        transition(cb,target.image,Aspect::eColor,Layout::eTransferSrcOptimal,Layout::ePresentSrcKHR,
                   Stage::eTransfer,Stage::eBottomOfPipe,Access::eTransferRead,{});
    } else {
        transition(cb,target.image,Aspect::eColor,Layout::eColorAttachmentOptimal,Layout::ePresentSrcKHR,
                   Stage::eColorAttachmentOutput,Stage::eBottomOfPipe,Access::eColorAttachmentWrite,{});
    }
    cb.end();
    const vk::PipelineStageFlags stage = Stage::eColorAttachmentOutput;
    const vk::SubmitInfo submit(1,&*frame.available,&stage,1,&cb,1,&*target.finished);
    device.resetFences(*frame.fence);
    context.queue.submit(submit,*frame.fence);
    if (capture) {
        wait();
        save(device,*pixels,swapchain->extent,format.format,options.screenshot);
    }
    const vk::PresentInfoKHR present(1,&*target.finished,1,&*swapchain->handle,&image);
    const auto presented = context.queue.presentKHR(&present);
    current = (current+1)%frameCount;
    if (presented == vk::Result::eErrorOutOfDateKHR) {
        resized = true;
        return false;
    }
    if (presented == vk::Result::eSuboptimalKHR) resized = true;
    else if (presented != vk::Result::eSuccess)
        throw std::runtime_error("Vulkan presentation failed: " + vk::to_string(presented));
    return true;
}

Renderer::Renderer(GLFWwindow* window, const Model& model, const TreeLayer* trees,
                   const ForestLayer* forests, const Options& options)
    : impl_(std::make_unique<Impl>(window,model,trees,forests,options)) {}
Renderer::~Renderer() = default;
bool Renderer::draw(const Camera& camera, bool capture) { return impl_->draw(camera,capture); }
void Renderer::finish() {
    impl_->device.waitIdle();
    std::cout << "Vulkan view: " << impl_->cameraView.draws.size() << " draw ranges, "
              << impl_->cameraView.visibleTrees << " visible trees and shrubs\n";
    if (impl_->options.profile && impl_->shadow) {
        auto& profile = impl_->sunProfile;
        for (auto& frame : impl_->frames) profile.collect(impl_->device,frame);
        std::cout << "Vulkan sun: " << impl_->shadowView.draws.size() << " draw ranges, "
                  << impl_->shadowView.visibleTrees << " tree and shrub casters";
        if (profile.samples)
            std::cout << ", " << profile.milliseconds/profile.samples << " ms GPU over " << profile.samples << " frames";
        std::cout << '\n';
        profile.milliseconds = 0;
        profile.samples = 0;
    }
}
} // namespace viewer::vulkan
