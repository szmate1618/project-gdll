#include "renderer.hpp"
#include "file_fingerprint.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr int width = 1280, height = 720, frames = 64, rounds = 4;
using Clock = std::chrono::steady_clock;
viewer::Model field() {
    viewer::Model model;
    viewer::Material material; material.baseColor = {.08f,.15f,.04f,1};
    model.materials.push_back(material);
    viewer::Primitive mesh; mesh.material = 0;
    mesh.vertices = {{{-500,0,-500},{0,1,0}}, {{500,0,-500},{0,1,0}},
                     {{500,0,500},{0,1,0}}, {{-500,0,500},{0,1,0}}};
    mesh.indices = {0,2,1,0,3,2};
    model.primitives.push_back(mesh);
    model.draws.push_back({0,glm::mat4(1),"terrain"});
    model.boundsMin = {-500,0,-500}; model.boundsMax = {500,0,500};
    return model;
}

void waitFor(GLuint query) {
    const auto deadline = Clock::now() + std::chrono::seconds(20);
    GLint ready = GL_FALSE;
    while (!ready) {
        glGetQueryObjectiv(query,GL_QUERY_RESULT_AVAILABLE,&ready);
        if (ready) break;
        if (Clock::now() > deadline) throw std::runtime_error("GPU timing timeout");
        glfwWaitEventsTimeout(.0005);
    }
}

void run(viewer::Renderer& renderer, const viewer::Camera& camera, const std::filesystem::path& output) {
    std::array<GLuint,4> queries{};
    glGenQueries(queries.size(),queries.data());
    std::ofstream csv(output / "samples.csv");
    csv << "round,enabled,frame,cpu_ms,gpu_ms\n" << std::setprecision(9);
    for (int round = 0; round < rounds; ++round) {
        for (int mode = 0; mode < 2; ++mode) {
            const bool enabled = (mode + round) % 2;
            renderer.setTerrainGrass(enabled);
            // Warmup includes shader/driver work; its final query is drained
            // before timing. At most four measured frames remain in flight.
            for (int i = 0; i < 16; ++i) renderer.render(camera,2);
            glBeginQuery(GL_TIME_ELAPSED,queries[0]); renderer.render(camera,2); glEndQuery(GL_TIME_ELAPSED);
            glFlush(); waitFor(queries[0]);
            std::array<double,frames> cpu{}, gpu{};
            const auto collect = [&](int frame) {
                const auto query = queries[frame % queries.size()];
                waitFor(query);
                GLuint64 ns = 0; glGetQueryObjectui64v(query,GL_QUERY_RESULT,&ns);
                gpu[frame] = ns / 1e6;
            };
            for (int i = 0; i < frames; ++i) {
                if (i >= int(queries.size())) collect(i-int(queries.size()));
                glBeginQuery(GL_TIME_ELAPSED,queries[i % queries.size()]);
                const auto start = Clock::now(); renderer.render(camera,2);
                cpu[i] = std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                glEndQuery(GL_TIME_ELAPSED); glFlush();
            }
            for (int i = frames-int(queries.size()); i < frames; ++i) collect(i);
            for (int i = 0; i < frames; ++i)
                csv << round << ',' << enabled << ',' << i << ',' << cpu[i] << ',' << gpu[i] << '\n';
            std::sort(gpu.begin(),gpu.end()); std::sort(cpu.begin(),cpu.end());
            std::cout << "round=" << round << " enabled=" << enabled << " GPU median=" << gpu[frames/2]
                      << " ms CPU=" << cpu[frames/2] << " ms draws=" << renderer.sceneStats().drawCalls << '\n';
            if (!round) renderer.writeScreenshot(output / (enabled ? "on.ppm" : "off.ppm"));
        }
    }
    glDeleteQueries(queries.size(),queries.data());
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3 && argc != 8) {
        std::cerr << "Usage: benchmark_terrain_grass --synthetic OUTPUT\n"
                     "   or: benchmark_terrain_grass MAP OUTPUT X Y Z YAW PITCH\n";
        return 2;
    }
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Terrain grass cost",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL(); glfwSwapInterval(0);
    int result = 0;
    try {
        const bool synthetic = std::string(argv[1]) == "--synthetic";
        if (!synthetic && argc != 8) throw std::runtime_error("Map view requires camera coordinates");
        const auto model = synthetic ? field() : viewer::loadModel(argv[1]);
        const std::filesystem::path output(argv[2]); std::filesystem::create_directories(output);
        viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
        renderer.resize(width,height);
        renderer.setHaze(false); renderer.setGroundFog(false); renderer.setFlashlight(false);
        viewer::Camera camera;
        camera.setPosition(argc == 8 ? glm::vec3(std::stof(argv[3]),std::stof(argv[4]),std::stof(argv[5])) : glm::vec3(0,1.7f,0));
        camera.setOrientation(argc == 8 ? std::stof(argv[6]) : -90, argc == 8 ? std::stof(argv[7]) : -25);
        std::ofstream metadata(output / "metadata.txt");
        metadata << "case=ground-detail-v3\nGPU=" << glGetString(GL_RENDERER) << "\nGL=" << glGetString(GL_VERSION)
                 << "\nresolution=1280x720\nrounds=4\nframes=64\nshadows=enabled\n"
                    "timing=asynchronous GL_TIME_ELAPSED, four-query ring; warmup and waits outside CPU timing\n"
                    "scope=frozen scenery including directional grass; excludes field refresh, simulation, trees, actors, audio and presentation\n"
                 << "map=" << argv[1] << "\nmap_sha256=" << (synthetic ? "synthetic" : viewer::fileSha256(argv[1]))
                 << "\neye=" << camera.position().x << ' ' << camera.position().y << ' ' << camera.position().z
                 << "\nyaw=" << camera.yawDegrees() << "\npitch=" << camera.pitchDegrees()
                 << "\ngrass_sha256=" << viewer::fileSha256(std::filesystem::path(VIEWER_SHADER_DIR).parent_path() /
                                                             "assets/terrain/grass_views.png")
                 << "\noverhead_sha256=" << viewer::fileSha256(std::filesystem::path(VIEWER_SHADER_DIR).parent_path() /
                                                                "assets/terrain/grass_overhead.png")
                 << "\nshader_sha256=" << viewer::fileSha256(std::filesystem::path(VIEWER_SHADER_DIR)/"basic.frag") << '\n';
        run(renderer,camera,output);
        viewer::Renderer::checkErrors("ground detail benchmark");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
