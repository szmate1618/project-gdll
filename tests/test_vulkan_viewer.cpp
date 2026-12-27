#include "vulkan/renderer.hpp"
#include "camera.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Model fixture() {
    // Red above green on the near card, with a transparent right half.
    // Blue terrain is drawn later and must show only through the opening.
    viewer::Model model;
    model.images.push_back({2,2,{255,0,0,255, 255,0,0,0, 0,255,0,255, 0,255,0,0}});
    model.textures.push_back({0});
    viewer::Material mask;
    mask.unlit = true;
    mask.alphaMode = "MASK";
    mask.baseColorTexture = 0;
    viewer::Material blue;
    blue.unlit = true;
    blue.baseColor = {0,0,1,1};
    model.materials = {mask,blue};
    viewer::Primitive card;
    card.material = 0;
    card.vertices = {
        {{-1,-1,-2},{0,0,1},{0,1}}, {{1,-1,-2},{0,0,1},{1,1}},
        {{ 1, 1,-2},{0,0,1},{1,0}}, {{-1,1,-2},{0,0,1},{0,0}}
    };
    card.indices = {0,1,2,0,2,3};
    model.primitives.push_back(card);
    card.material = 1;
    for (auto& vertex : card.vertices) vertex.position *= 2;
    model.primitives.push_back(card);
    model.draws.push_back({0,glm::mat4(1),"mask"});
    model.draws.push_back({1,glm::mat4(1),"terrain"});
    return model;
}

std::vector<unsigned char> readPixels(const std::filesystem::path& path, int width, int height) {
    std::ifstream input(path,std::ios::binary);
    std::string magic;
    int w=0, h=0, max=0;
    input >> magic >> w >> h >> max;
    require(magic == "P6" && w == width && h == height && max == 255, "Unexpected Vulkan screenshot size");
    input.get();
    std::vector<unsigned char> data(3*w*h);
    require(bool(input.read(reinterpret_cast<char*>(data.data()), data.size())), "Incomplete screenshot");
    return data;
}

void checkPixels(const std::filesystem::path& path, int w, int h) {
    const auto data = readPixels(path,w,h);
    const auto pixel = [&](int x, int y, int channel) {
        const auto offset = 3*(y*w+x);
        for (int c=0; c<3; ++c)
            require(c == channel ? data[offset+c] > 220 : data[offset+c] < 60,
                    "Unexpected texture orientation, mask, depth or screenshot channel order");
    };
    // Sample the centers of the four filtered texels. Half a world unit
    // at two metres projects to sqrt(3)/8 of the image height at 60°.
    const int offset = int(h*std::sqrt(3.)/8);
    pixel(w/2-offset,h/2-offset,0);
    pixel(w/2-offset,h/2+offset,1);
    pixel(w/2+offset,h/2-offset,2);
    pixel(w/2+offset,h/2+offset,2);
}

void checkSunReceivers(GLFWwindow* window) {
    const auto square = [](float radius) {
        viewer::Model model;
        model.materials.emplace_back();
        viewer::Primitive mesh;
        mesh.material = 0;
        for (auto xz : {glm::vec2(-1,-1),glm::vec2(-1,1),glm::vec2(1,1),glm::vec2(1,-1)})
            mesh.vertices.push_back({{xz.x*radius,0,xz.y*radius},{0,1,0}});
        mesh.indices = {0,1,2,0,2,3};
        model.primitives.push_back(mesh);
        model.draws.push_back({0,glm::mat4(1),"square"});
        return model;
    };
    const auto ground = square(40);
    // Overlapping cards far above the camera cast onto the center of the image.
    viewer::TreeLayer trees;
    auto& card = trees.assets.emplace_back().model;
    card = square(3);
    card.materials.front().alphaMode = "MASK";
    card.materials.front().unlit = true;
    const auto center = viewer::SunLighting{}.direction * 30.f;
    viewer::TreeInstance tree;
    tree.transform = glm::translate(glm::mat4(1),center);
    tree.boundsMin = center - glm::vec3(3,0,3);
    tree.boundsMax = center + glm::vec3(3,0,3);
    trees.instances.assign(256,tree);

    viewer::Camera camera;
    camera.setPosition({0,10,30});
    camera.setOrientation(-90,-18.435f);
    int w,h;
    glfwGetFramebufferSize(window,&w,&h);
    const auto capture = [&](bool crop, bool cast) {
        viewer::vulkan::Options options;
        options.allowSoftware = true;
        options.treeCanopyShading = false;
        options.treeShadows = cast;
        options.sunReceiverCulling = crop;
        options.shadowSize = 2048;
        options.profile = true;
        options.screenshot = !cast ? "vulkan-sun-clear.ppm" : crop ? "vulkan-sun-mask.ppm" : "vulkan-sun-full.ppm";
        viewer::vulkan::Renderer renderer(window,ground,&trees,nullptr,options);
        require(renderer.draw(camera,true), "Vulkan sun test missed presentation");
        renderer.finish();
        return readPixels(options.screenshot,w,h);
    };
    const auto full = capture(false,true);
    const auto masked = capture(true,true);
    const auto clear = capture(true,false);
    const auto middle = 3*((h/2)*w+w/2);
    require(clear[middle] > full[middle]+50, "Vulkan reference lost the offscreen shadow");
    require(masked == full, "Vulkan receiver mask changed a visible shadow");
}

void render(GLFWwindow* window, bool coarse) {
    const auto model = fixture();
    viewer::Camera camera;
    camera.setPosition({0,0,0});
    camera.setOrientation(-90,0);
    viewer::vulkan::Options options;
    options.allowSoftware = true;
    options.coarseTerrain = coarse;
    options.shadowSize = coarse ? 256 : 0;
    options.frames = 8;
    options.screenshot = coarse ? "vulkan-coarse.ppm" : "vulkan-full.ppm";
    viewer::vulkan::Renderer renderer(window,model,nullptr,nullptr,options);
    for (int step=0; step<2; ++step) {
        const int width = step ? 384 : 320, height = step ? 288 : 240;
        glfwSetWindowSize(window,width,height);
        // A fast hidden swapchain can finish all four frames before the
        // desktop acknowledges the resize. Start only at the requested size.
        const auto deadline = glfwGetTime()+1;
        int w,h;
        do {
            glfwGetWindowSize(window,&w,&h);
            if (w == width && h == height) break;
            glfwWaitEventsTimeout(.01);
        } while (glfwGetTime() < deadline);
        require(w == width && h == height, "Vulkan test window did not resize");
        int completed = 0;
        for (int attempt=0; attempt<20 && completed<4; ++attempt) {
            glfwPollEvents();
            if (renderer.draw(camera,completed==3)) ++completed;
        }
        require(completed == 4, "Vulkan did not resume presentation after resize");
        glfwGetFramebufferSize(window,&w,&h);
        checkPixels(options.screenshot,w,h);
    }
    renderer.finish();
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    int result = 0;
    try {
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API,GLFW_NO_API);
        std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
            glfwCreateWindow(320,240,"Vulkan test",nullptr,nullptr),glfwDestroyWindow);
        if (!window || !glfwVulkanSupported()) result = 77;
        else {
            render(window.get(),true);
            render(window.get(),false);
            checkSunReceivers(window.get());
            require(!glfwGetCurrentContext(), "The Vulkan test created an OpenGL context");
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    glfwTerminate();
    return result;
}
