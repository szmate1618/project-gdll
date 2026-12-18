#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include "forest_layer.hpp"
#include "renderer.hpp"
#include "tree_layer.hpp"
#include "water_layer.hpp"
#include <GLFW/glfw3.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;
constexpr int width = 1280, height = 720, frames = 128, warmup = 48, rounds = 6;

struct View {
    const char* name;
    glm::vec3 eye;
    float yaw, pitch;
};
constexpr View views[] = {
    {"lake", {464.16f, -19.75f, 2551.15f}, 170.f, -43.f},
    {"shore", {567.f, -20.4f, 2539.f}, -130.f, -22.f},
    {"creek", {-988.9f, 17.6f, -2712.1f}, 33.6f, -16.f},
    {"grass", {2991.82f, 39.254f, -507.753f}, -135.f, 1.11082f},
    {"street", {-526.465f, .127522f, 296.095f}, -90.f, 0.f}
};

struct Scene {
    std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window{nullptr, glfwDestroyWindow};
    std::unique_ptr<viewer::Renderer> renderer;
    Scene(const viewer::Model& model, const viewer::TreeLayer& trees, const viewer::ForestLayer& forest,
          const fs::path& shaders) {
        window.reset(glfwCreateWindow(width, height, "Water terrain benchmark", nullptr, nullptr));
        if (!window) throw std::runtime_error("Cannot create the OpenGL 3.3 window");
        glfwMakeContextCurrent(window.get());
        viewer::initializeOpenGL();
        glfwSwapInterval(0);
        renderer = std::make_unique<viewer::Renderer>(model,shaders,&trees,nullptr,&forest);
        renderer->setTerrainMaterial(viewer::TerrainMaterial::Full); // Compare draw order at identical resolution.
        renderer->resize(width,height);
        renderer->setSky(true);
        renderer->setShadows(true);
        renderer->setGroundFog(false);
        renderer->setDayNightLighting(viewer::dayNightLighting(16.0));
    }
    // The renderer releases its GL objects before this scene's window closes.
    ~Scene() { glfwMakeContextCurrent(window.get()); }
};

struct Mode {
    const char* name;
    Scene* scene;
    std::optional<bool> deferred;
};

void timeRound(viewer::Renderer& renderer, const viewer::Camera& camera, std::ostream& out,
               const char* view, const char* mode, int round) {
    for (int i = 0; i < warmup; ++i) renderer.render(camera,5.25+i/60.);
    glFinish();
    std::array<GLuint,4> queries{};
    glGenQueries(queries.size(),queries.data());
    struct Sample {
        GLuint64 nanoseconds;
        std::size_t draws;
        bool deferred;
    };
    std::array<Sample,frames> samples{};
    const auto collect = [&](int i) {
        glGetQueryObjectui64v(queries[i % queries.size()], GL_QUERY_RESULT, &samples[i].nanoseconds);
    };
    for (int i = 0; i < frames; ++i) {
        if (i >= int(queries.size())) collect(i - int(queries.size()));
        glBeginQuery(GL_TIME_ELAPSED,queries[i % queries.size()]);
        renderer.render(camera,5.25+i/60.);
        glEndQuery(GL_TIME_ELAPSED);
        glFlush();
        samples[i].draws = renderer.sceneStats().drawCalls;
        samples[i].deferred = renderer.sceneStats().deferredTerrain;
    }
    for (int i = frames-int(queries.size()); i < frames; ++i) collect(i);
    glDeleteQueries(queries.size(),queries.data());
    for (int i = 0; i < frames; ++i) {
        const auto& sample = samples[i];
        out << view << ',' << mode << ',' << round << ',' << i << ',' << sample.nanoseconds / 1e6 << ','
            << sample.draws << ',' << sample.deferred << '\n';
    }
}

std::array<std::string,2> capture(viewer::Renderer& renderer, const viewer::Camera& camera,
                                  const fs::path& image = {}) {
    renderer.render(camera,5.25);
    if (!image.empty()) renderer.writeScreenshot(image);
    std::string pixels(width*height*4,'\0');
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    const auto color = viewer::dataSha256(pixels);
    glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,pixels.data());
    return {color,viewer::dataSha256(pixels)};
}

void run(const fs::path& map, const fs::path& water, const fs::path& shaders, const fs::path& output,
         const fs::path& reference, bool capturesOnly) {
    auto model = viewer::loadModel(map);
    const auto treePath = map.parent_path() / "trees.instances.json";
    const auto forestPath = map.parent_path() / "osm/forest_patches.json";
    auto trees = viewer::loadTreeLayer(treePath,map);
    viewer::applyWaterLayer(model,water,map,&trees);
    const auto forest = viewer::loadForestLayer(forestPath,map,model,viewer::CollisionWorld(model),trees);
    Scene current(model,trees,forest,shaders);
    std::unique_ptr<Scene> previous;
    if (!reference.empty()) previous = std::make_unique<Scene>(model,trees,forest,reference);
    const std::array<Mode,4> modes{{
        {"off", &current, false}, {"on", &current, true},
        {"previous", previous.get(), false}, {"auto", &current, std::nullopt}
    }};
    fs::create_directories(output);
    std::ofstream meta(output/"metadata.txt"), samples(output/"samples.csv"), images(output/"captures.csv");
    if (!meta || !samples || !images) throw std::runtime_error("Cannot create benchmark output files");
    meta << "GPU=" << glGetString(GL_RENDERER) << "\nGL=" << glGetString(GL_VERSION)
         << "\nresolution=1280x720\nrounds=" << rounds << "\nwarmup=" << warmup << "\nframes=" << frames
         << "\nmap=" << viewer::fileSha256(map) << "\nwater=" << viewer::fileSha256(water)
         << "\ntrees=" << viewer::fileSha256(treePath) << "\nforests=" << viewer::fileSha256(forestPath)
         << "\nvertex=" << viewer::fileSha256(shaders/"basic.vert") << "\nfragment=" << viewer::fileSha256(shaders/"basic.frag") << '\n';
    if (previous) meta << "reference_vertex=" << viewer::fileSha256(reference/"basic.vert")
                       << "\nreference_fragment=" << viewer::fileSha256(reference/"basic.frag") << '\n';
    samples << "view,mode,round,frame,gpu_ms,town_draws,deferred\n" << std::setprecision(9);
    images << "view,mode,color_sha256,depth_sha256\n";
    for (const auto& view : views) {
        viewer::Camera camera;
        camera.setPosition(view.eye);
        camera.setOrientation(view.yaw,view.pitch);
        std::array<std::string,2> direct;
        for (const auto& mode : modes) {
            if (!mode.scene || (capturesOnly && mode.deferred.has_value())) continue;
            glfwMakeContextCurrent(mode.scene->window.get());
            auto& renderer = *mode.scene->renderer;
            renderer.setDeferredTerrain(mode.deferred);
            const auto image = mode.deferred.has_value() ? fs::path{} : output / (std::string(view.name) + ".ppm");
            const auto hashes = capture(renderer, camera, image);
            images << view.name << ',' << mode.name << ',' << hashes[0] << ',' << hashes[1] << '\n';
            if (&mode == &modes.front()) direct = hashes;
            else if (!capturesOnly && mode.scene == &current && hashes != direct)
                throw std::runtime_error(std::string("Terrain pass changed color or depth at ")+view.name);
        }
        if (capturesOnly) continue;
        // Reverse both pairs every round. On/off isolates the draw, and the
        // previous/automatic pair measures the complete optimization.
        for (int r = 0; r < rounds; ++r) {
            for (std::size_t i = 0; i < modes.size(); ++i) {
                const auto& mode = modes[r%2 ? modes.size()-1-i : i];
                if (!mode.scene) continue;
                glfwMakeContextCurrent(mode.scene->window.get());
                mode.scene->renderer->setDeferredTerrain(mode.deferred);
                timeRound(*mode.scene->renderer,camera,samples,view.name,mode.name,r);
                viewer::Renderer::checkErrors("water terrain timing");
            }
        }
        samples.flush();
        std::cout << view.name << " complete\n" << std::flush;
    }
    viewer::Renderer::checkErrors("water terrain capture");
    if (!samples || !images || !meta) throw std::runtime_error("Could not write water terrain results");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 5 && argc != 6) {
        std::cerr << "Usage: benchmark_water_terrain MAP WATER SHADERS OUTPUT [REFERENCE_SHADERS | --captures-only]\n";
        return 1;
    }
    if (!glfwInit()) { std::cerr << "Cannot initialize GLFW\n"; return 1; }
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    int status = 0;
    try {
        const bool capturesOnly = argc == 6 && std::string(argv[5]) == "--captures-only";
        run(argv[1],argv[2],argv[3],argv[4],argc == 6 && !capturesOnly ? argv[5] : "",capturesOnly);
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; status = 1; }
    glfwTerminate();
    return status;
}
