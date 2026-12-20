#include "renderer.hpp"
#include "zombie_gpu_crowd.hpp"
#include "camera_occlusion.hpp"
#include "outdoor_trials.hpp"
#include "visibility_graph_trial.hpp"
#include "frame_profile.hpp"
#include "frame_stage_profile.hpp"
#include "file_fingerprint.hpp"
#include "simulation_clock.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t population = 100000;
constexpr int width = 1280, height = 720, rounds = 6, frames = 64;
constexpr float halfField = 600, radius = 500, dt = 1.f / 60;
#ifdef VIEWER_BENCHMARK_TREE_HIZ
constexpr int variants = 2;
#else
constexpr int variants = 1;
#endif

void selectVariant(viewer::Renderer& renderer, bool enabled) {
#ifdef VIEWER_BENCHMARK_TREE_HIZ
    renderer.setTreeHiZMode(enabled ? viewer::TreeHiZMode::Cull : viewer::TreeHiZMode::Off);
#else
    (void)renderer;
    if (enabled) throw std::logic_error("This renderer has no Hi-Z prototype");
#endif
}

double milliseconds(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end-start).count();
}

viewer::Model openField() {
    viewer::Model scene;
    viewer::Material ground; ground.baseColor = {.18f,.23f,.12f,1};
    scene.materials.push_back(ground);
    viewer::Primitive mesh; mesh.material = 0;
    for (const auto point : {glm::vec3(-halfField,0,-halfField), glm::vec3(-halfField,0,halfField),
                             glm::vec3(halfField,0,halfField), glm::vec3(halfField,0,-halfField)}) {
        viewer::Vertex vertex; vertex.position = point; vertex.normal = {0,1,0};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,1,2,0,2,3};
    scene.primitives.push_back(std::move(mesh));
    scene.draws.push_back({0,glm::mat4(1),"terrain_benchmark"});
    scene.boundsMin = {-halfField,0,-halfField}; scene.boundsMax = {halfField,0,halfField};
    return scene;
}

struct Window {
    GLFWwindow* handle = nullptr;
    explicit Window(bool compute) {
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW; a hardware GPU/display is required");
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,compute ? 4 : 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        handle = glfwCreateWindow(width,height,"100,000 zombie rendering benchmark",nullptr,nullptr);
        if (!handle) { glfwTerminate(); throw std::runtime_error(compute ? "Cannot create an OpenGL 4.3 context" :
                                                                "Cannot create an OpenGL 3.3 context"); }
        glfwMakeContextCurrent(handle); glfwSwapInterval(0); viewer::initializeOpenGL();
    }
    ~Window() { glfwDestroyWindow(handle); glfwTerminate(); }
};

void drain(viewer::FrameProfile& profile, std::size_t limit = 0) {
    glFlush();
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    while (profile.pending() > limit) {
        profile.collect();
        if (Clock::now() > deadline) throw std::runtime_error("GPU timestamp drain timed out");
        if (profile.pending() > limit) glfwWaitEventsTimeout(.0005);
    }
}

void finishWarmup() {
    const auto fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
    if (!fence) throw std::runtime_error("Cannot fence crowd warmup");
    glFlush();
    const auto deadline=Clock::now()+std::chrono::seconds(30);
    for (;;) {
        const auto result=glClientWaitSync(fence,0,0);
        if (result==GL_ALREADY_SIGNALED || result==GL_CONDITION_SATISFIED) break;
        if (result==GL_WAIT_FAILED || Clock::now()>deadline) {
            glDeleteSync(fence); throw std::runtime_error("Crowd warmup fence failed");
        }
        glfwWaitEventsTimeout(.0005);
    }
    glDeleteSync(fence);
}

void checkPopulation(const viewer::Renderer& renderer, std::size_t wounded) {
    if (renderer.zombieCount() != population || renderer.zombieVisibleCount() != population ||
        renderer.zombieRenderStats().distanceCulled != 0 ||
        renderer.zombieRenderStats().cameraLevels != std::array<std::size_t,4>{wounded,0,0,population-wounded} ||
        (!wounded && renderer.zombieDrawCalls() != 10))
        throw std::runtime_error("Standard benchmark must submit all 100,000 zombies; no distance/frustum shortcut is allowed");
}

using GpuCrowd = viewer::ZombieGpuCrowd;

GpuCrowd::Counts checkCommands(const GpuCrowd& gpu, const viewer::ZombieRenderStats& reference,
                              std::size_t expectedFrames) {
    const auto records = gpu.readCounts();
    if (records.size() != expectedFrames) throw std::runtime_error("Incomplete GPU crowd history");
    for (const auto& frame : records)
        if (frame.camera != reference.cameraLevels || frame.shadow != reference.shadowLevels ||
            frame.triangles != reference.cameraTriangles || frame.draws != 10)
            throw std::runtime_error("GPU crowd command counts differ from the 100k reference");
    return records.back();
}

using Poses = std::vector<std::pair<float, int>>;
Poses snapshot(const viewer::ZombieLayer& zombies) {
    Poses poses;
    poses.reserve(zombies.instances.size());
    for (const auto& actor : zombies.instances)
        poses.emplace_back(actor.displayedAnimationFrame, actor.displayedAnimationFrame < 0 ? -1 : actor.displayedAnimationClip);
    return poses;
}

// Exercise clock-only updates outside timing. Two acknowledged batches
// before one draw must leave the latest pose in the resident buffer.
void checkGpuUpdates(viewer::Renderer& renderer, viewer::ZombieLayer& zombies, const viewer::Camera& camera) {
    const auto original = snapshot(zombies);
    const auto id = population - 1;
    auto& actor = zombies.instances[id];
    auto& seconds = actor.walking ? actor.walkSeconds : actor.idleSeconds;
    const double saved = seconds;
    const auto setClock = [&](double value) {
        seconds = value;
        zombies.markAnimationClockChanged(id);
        renderer.updateZombies(zombies);
    };
    const auto draw = [&] { renderer.render(camera,.5,{},.5); };
    setClock(1.25);
    draw();
    const auto advanced = snapshot(zombies);
    if (original[id] == advanced[id]) throw std::runtime_error("Clock test did not change the reference pose");
    setClock(saved);
    GpuCrowd gpu(renderer,GpuCrowd::Mode::UpdateChanged,3);
    draw();
    setClock(1.25);
    draw();
    if (gpu.uploadedActors() != population + 1 || snapshot(zombies) != advanced)
        throw std::runtime_error("Single GPU clock update mismatch");
    setClock(.25);
    setClock(saved);
    draw();
    if (snapshot(zombies) != original) throw std::runtime_error("Stale GPU clock after multiple updates");
    checkCommands(gpu,renderer.zombieRenderStats(),3);
}

// The overview alone cannot detect missing culling, near meshes, pose
// retirement or shadow-only actors. Check a ground camera outside timing.
void checkGpuViews(viewer::Renderer& renderer, const viewer::ZombieLayer& zombies, const viewer::CollisionWorld& world,
                   const viewer::Camera& overview, const std::filesystem::path& output) {
    const auto overviewStats = renderer.zombieRenderStats();
    const auto all = snapshot(zombies);
    auto ground = overview;
    const auto target = std::min_element(zombies.instances.begin(), zombies.instances.end(), [](const auto& a, const auto& b) {
        return glm::length(glm::vec3(a.restRoot[3])) < glm::length(glm::vec3(b.restRoot[3]));
    });
    const auto feet = glm::vec3(target->restRoot[3]);
    ground.setPosition(feet + glm::vec3(0,2.4f,5));
    ground = ground.aimed(feet + glm::vec3(0,1.15f,0) - ground.position());
    renderer.setZombieDrawDistance(160);
    renderer.render(ground,.5,{},.5);
    const auto reference = renderer.zombieRenderStats();
    const auto nearby = snapshot(zombies);
    const auto hit = renderer.traceZombieShot(ground.position(), ground.direction(), world);
    if (!hit || !reference.shadowTriangles || renderer.zombieVisibleCount() == population ||
        std::find(reference.cameraLevels.begin(),reference.cameraLevels.end(),0) != reference.cameraLevels.end())
        throw std::runtime_error("Ground camera must exercise shot tracing, all LODs, shadows and culling");
    renderer.writeScreenshot(output / "baseline-ground.ppm");
    for (auto mode : {GpuCrowd::Mode::PublishPoses, GpuCrowd::Mode::RenderOnly}) {
        const bool publish = mode == GpuCrowd::Mode::PublishPoses;
        const std::string name = publish ? "gpu" : "gpu-only";
        GpuCrowd gpu(renderer, mode, 2);
        renderer.setZombieDrawDistance(0);
        renderer.render(overview,.5,{},.5);
        if (publish && all != snapshot(zombies)) throw std::runtime_error("GPU overview pose mismatch");
        renderer.writeScreenshot(output / (name+".ppm"));
        renderer.setZombieDrawDistance(160);
        renderer.render(ground,.5,{},.5);
        const auto counts = gpu.readCounts();
        if (counts.size()!=2 || counts[0].camera != overviewStats.cameraLevels ||
            counts[1].camera != reference.cameraLevels || counts[1].shadow != reference.shadowLevels ||
            counts[1].triangles != reference.cameraTriangles)
            throw std::runtime_error("GPU crowd visibility or LOD mismatch");
        if (publish) {
            const auto shot = renderer.traceZombieShot(ground.position(), ground.direction(), world);
            if (nearby != snapshot(zombies) || !shot || shot->claim.zombie != hit->claim.zombie ||
                shot->claim.bone != hit->claim.bone || shot->distance != hit->distance)
                throw std::runtime_error("GPU ground camera pose or shot mismatch");
        }
        renderer.writeScreenshot(output / (name+"-ground.ppm"));
    }
    renderer.setZombieDrawDistance(0);
    renderer.render(overview,.5,{},.5);
    checkPopulation(renderer,0);
    viewer::Renderer::checkErrors("GPU crowd validation");
    std::cout << "Ground view matched LODs";
    for (auto count : reference.cameraLevels) std::cout << ' ' << count;
    std::cout << ", shadow triangles " << reference.shadowTriangles << ", shot actor " << hit->claim.zombie << '\n';
}

// Change render transforms without adding navigation or collision work. Use
// the original placement each step so all rounds visit exactly the same poses.
void moveCrowd(viewer::ZombieLayer& zombies, double seconds, std::size_t moving) {
    const auto turn = glm::rotate(glm::mat4(1), float(seconds), glm::vec3(0,1,0));
    for (std::size_t id = 0; id < moving; ++id) {
        auto& actor = zombies.instances[id];
        actor.walkSeconds = seconds;
        actor.transform = (id & 2) ? turn * actor.restTransform : actor.restTransform;
        actor.transform[3] = actor.restTransform[3];
        actor.transform[3].x += float(seconds) * (actor.running ? 2.5f : -1.2f);
        zombies.markTransformChanged(id);
    }
}

const char* scenarioName(std::size_t moving, std::size_t wounded) {
    if (moving && moving < population) return "zombies-open-100k-mixed-v1";
    if (moving) return "zombies-open-100k-moving-v1";
    return wounded ? "zombies-open-100k-wounded-v1" : "zombies-open-100k-v1";
}

void metadata(const std::filesystem::path& output, const std::filesystem::path& assets,
              const viewer::ZombieLayer& zombies, const viewer::Camera& camera, const viewer::Renderer& renderer,
              std::size_t wounded, int comparisonVariants, std::size_t moving) {
    std::ofstream file(output / "metadata.txt");
    if (!file) throw std::runtime_error("Cannot write benchmark metadata");
    file << "scenario=" << scenarioName(moving,wounded)
         << "\ndepth_mode=" << int(renderer.sceneDepthMode()) << "\nresolution=" << width << 'x' << height
         << "\nsun_shadow_resolution=" << renderer.sunShadowResolution()
         << "\nfield_m=1200x1200\nplacement_radius_m=" << radius << "\npopulation=" << population
         << "\nassets=" << zombies.assets.size() << "\nwounded_actors=" << wounded << "\nmoving_actors=" << moving
         << "\nwound_mask=" << (wounded ? "all-zero vertex mask; full wound rendering without removed geometry or physics" : "none")
         << "\nrounds=" << rounds << "\nframes_per_round=" << frames
         << "\ncomparison_variants=" << comparisonVariants
         << "\nrendered=" << renderer.zombieVisibleCount() << "\ndraw_calls=" << renderer.zombieDrawCalls()
         << "\ntriangles=" << renderer.zombieRenderStats().cameraTriangles << "\ncamera_lod_counts=";
    for (std::size_t i=0;i<4;++i) file << (i ? " " : "") << renderer.zombieRenderStats().cameraLevels[i];
    file << "\nshadow_lod_counts=";
    for (std::size_t i=0;i<4;++i) file << (i ? " " : "") << renderer.zombieRenderStats().shadowLevels[i];
    const auto eye = camera.position();
    file << "\neye=" << eye.x << ' ' << eye.y << ' ' << eye.z << "\nyaw=" << camera.yawDegrees()
         << "\npitch=" << camera.pitchDegrees() << "\nanimation=deterministic 60 Hz timeline with stable individual phases"
         << "\ndistance_culling=disabled\nmesh_lod=normal distance policy, three prepared levels required"
         << "\nshadows=normal enabled policy; camera/light visibility independent\nfog=disabled"
         << "\ncpu_simulation=" << (moving ? "render transforms and clocks, half turning, idle behavior update" :
             "idle zombie behavior update; observer outside activation range")
         << "\nno_audio_player_or_dynamic_physics=true\nvegetation=none"
#ifdef VIEWER_BENCHMARK_TREE_HIZ
         << "\nhiz_note=vegetation-only prototype skips pyramid construction without trees"
#else
         << "\nhiz_note=no Hi-Z prototype in this renderer"
#endif
         << "\ngpu=" << glGetString(GL_RENDERER) << "\nOpenGL=" << glGetString(GL_VERSION) << '\n';
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(assets))
        if (entry.is_regular_file() && (entry.path().extension()==".glb" || entry.path().extension()==".gltf" ||
                                       entry.path().filename()=="lods.json")) files.push_back(entry.path());
    std::sort(files.begin(),files.end());
    for (const auto& path : files) file << "sha256 " << path.filename().string() << ' ' << viewer::fileSha256(path) << '\n';
}
} // namespace

int main(int argc, char** argv) {
    bool surfaces = false, compareSurfaces = false, worldShading = false, allMoving = false;
    bool compareStreaming = false, compareGpu = false, compareUpdates = false;
    bool outdoor=false, compareDepth=false, compareOcclusion=false, fullViewOnly=false, connected=false;
    std::vector<char*> positional{argv[0]};
    std::filesystem::path graphBake;
    for (int i=1;i<argc;++i) {
        if (std::string_view(argv[i])=="--visibility-graphs" && i+1<argc) { graphBake=argv[++i]; compareOcclusion=true; }
        else if (std::string_view(argv[i])=="--compare-outdoor") outdoor=true;
        else if (std::string_view(argv[i])=="--compare-depth") compareDepth=true;
        else if (std::string_view(argv[i])=="--surface-buffer") surfaces=true;
        else if (std::string_view(argv[i])=="--world-shading-cache") worldShading=true;
        else if (std::string_view(argv[i])=="--moving") allMoving=true;
        else if (std::string_view(argv[i])=="--compare-surfaces") compareSurfaces=true;
        else if (std::string_view(argv[i])=="--compare-streaming") compareStreaming=true;
        else if (std::string_view(argv[i])=="--compare-gpu-crowd") compareGpu=true;
        else if (std::string_view(argv[i])=="--compare-gpu-updates") compareUpdates=true;
        else if (std::string_view(argv[i])=="--connected-portals") { connected=true; compareOcclusion=true; }
        else if (std::string_view(argv[i])=="--compare-occlusion") compareOcclusion=true;
        else if (std::string_view(argv[i])=="--full-view-only") fullViewOnly=true;
        else positional.push_back(argv[i]);
    }
    argc=int(positional.size()); argv=positional.data();
    constexpr auto usage = "Usage: benchmark_zombie_crowd ZOMBIE_MODEL_DIRECTORY OUTPUT_DIRECTORY"
                           " [--moving | --moving-count N] [--wounded N] [--shadow-resolution N] [--distant-cache 0|1] [--depth-mode 0|1|2] [--surface-buffer | --world-shading-cache]"
                           " [--compare-gpu-crowd | --compare-gpu-updates | --compare-streaming | --compare-outdoor | --compare-depth | --compare-surfaces | --compare-occlusion [--full-view-only] | --visibility-graphs BAKE | --connected-portals]\n";
    if (argc<3 || (compareGpu && compareUpdates) || (fullViewOnly && !compareOcclusion) || (surfaces && compareSurfaces) ||
        (worldShading && (surfaces || compareSurfaces))) {
        std::cerr << usage;
        return 1;
    }
    try {
        compareGpu = compareGpu || compareUpdates;
        std::size_t moving = allMoving ? population : 0;
        std::size_t wounded = 0;
        bool distantCache = false;
        std::optional<int> shadowResolution;
        std::optional<viewer::SceneDepthMode> depthMode;
        for (int argument=3; argument<argc; argument+=2) {
            if (argument+1 >= argc) throw std::runtime_error(usage);
            const std::string_view option(argv[argument]), input(argv[argument+1]);
            std::size_t value = 0;
            const auto parsed = std::from_chars(input.data(),input.data()+input.size(),value);
            if (parsed.ec != std::errc{} || parsed.ptr != input.data()+input.size())
                throw std::runtime_error("Benchmark options require nonnegative integer values");
            if (option == "--depth-mode" && value <= 2) depthMode = static_cast<viewer::SceneDepthMode>(value);
            else if (option == "--wounded" && value <= population) wounded = value;
            else if (option == "--moving-count" && !allMoving && value <= population) moving = value;
            else if (option == "--distant-cache" && value <= 1) distantCache = value != 0;
            else if (option == "--shadow-resolution" && value > 0 && value <= std::size_t(std::numeric_limits<int>::max()))
                shadowResolution = static_cast<int>(value);
            else throw std::runtime_error(usage);
        }
        if (compareStreaming && (surfaces || wounded == population))
            throw std::runtime_error("Streaming comparison needs ordinary camera instances");
        if (compareGpu && (surfaces || wounded))
            throw std::runtime_error("GPU crowd comparison requires intact ordinary camera instances");
        const std::filesystem::path assets(argv[1]), output(argv[2]);
        std::filesystem::create_directories(output);
        const auto scene = openField(); const viewer::CollisionWorld world(scene);
        auto zombies = viewer::loadZombieLayer(assets,world,scene,{0,0},population,radius);
        if (zombies.assets.size()!=10 || zombies.lodAssets.size()!=10 ||
            std::any_of(zombies.lodAssets.begin(),zombies.lodAssets.end(),[](const auto& levels){return levels.size()!=3;}))
            throw std::runtime_error("Standard case requires all ten character variants and three prepared LODs; see assets/zombies/README.md");
        // A nonempty zero mask exercises wound rendering without shooting,
        // physics or removed surfaces. Wounded actors retain the normal full
        // mesh policy; the remaining overview population stays at LOD3.
        std::vector<std::vector<std::uint8_t>> masks(zombies.assets.size());
        if (wounded) {
            for (std::size_t asset=0; asset<zombies.assets.size(); ++asset) {
                std::size_t vertices = 0;
                for (const auto& primitive : zombies.assets[asset].model.primitives) vertices += primitive.vertices.size();
                masks[asset].resize((vertices+7)/8);
            }
            for (std::size_t id=0; id<wounded; ++id) zombies.setWoundMask(id,masks[zombies.instances[id].asset]);
        }
        for (std::size_t id=0; id<moving; ++id) {
            zombies.instances[id].walking = true;
            zombies.instances[id].running = id % 2 != 0;
        }
        viewer::Camera camera; camera.frame(zombies.boundsMin,zombies.boundsMax,float(width)/height);
        Window window(compareGpu);
        std::cout << "GPU " << glGetString(GL_RENDERER) << "\nScenario "
                  << scenarioName(moving,wounded) << '\n' << std::flush;
        viewer::CameraOcclusion general(scene, viewer::CameraOcclusionMode::General);
        viewer::CameraOcclusion indoor(scene, fullViewOnly ? viewer::CameraOcclusionMode::IndoorFullView
                                                            : viewer::CameraOcclusionMode::Indoor);
        std::array<viewer::CameraOcclusion*,3> policies{nullptr, &general, &indoor};
        std::array<const char*,3> policyNames{"off", "general", "indoor"};
        std::optional<viewer::TerrainHorizon> ridge;
        if (outdoor) ridge.emplace(scene);
        viewer::Renderer renderer(scene,"shaders",nullptr,&zombies);
        renderer.setWorldShadingCache(worldShading, scene);
        renderer.setDistantSceneCache(distantCache);
        renderer.setSurfaceBuffer(surfaces);
        if (depthMode) renderer.setSceneDepthMode(*depthMode);
        viewer::CameraOcclusion current(scene,viewer::CameraOcclusionMode::IndoorFullView), targeted(scene);
        if (connected) {
            policies={nullptr,&current,&targeted};
            policyNames={"off","whole","connected"};
        }
        std::unique_ptr<viewer::trial::VisibilityGraphTrial> portals, street;
        if (!graphBake.empty()) {
            using Trial=viewer::trial::VisibilityGraphTrial;
            portals=std::make_unique<Trial>(scene,Trial::Kind::Portals,graphBake,nullptr);
            street=std::make_unique<Trial>(scene,Trial::Kind::Street,graphBake,nullptr);
            policies={&current,portals.get(),street.get()};
            policyNames={"current","portals","street"};
        }
        renderer.resize(width,height); renderer.setZombieDrawDistance(0);
        if (shadowResolution) renderer.setSunShadowResolution(*shadowResolution);
        renderer.setHaze(false); renderer.setGroundFog(false);
        renderer.render(camera,.5,{},.5); checkPopulation(renderer,wounded);
        const auto reference = renderer.zombieRenderStats();
        const int trialCount = outdoor ? 6 : compareDepth || compareOcclusion || compareGpu ? 3 :
            compareSurfaces || compareStreaming ? 2 : 1;
        metadata(output,assets,zombies,camera,renderer,wounded,variants * trialCount,moving);
        {
            std::ofstream extra(output / "metadata.txt", std::ios::app);
            extra << "distant_cache=" << distantCache << "\ndistant_cache_active=" << renderer.distantCacheStats().active
                  << "\nsurface_buffer=" << surfaces << "\ncompare_surfaces=" << compareSurfaces
                  << "\nworld_shading_cache=" << worldShading
                  << "\nworld_ground=" << renderer.sceneStats().world.ground
                  << "\nworld_wall_pages=" << renderer.sceneStats().world.wallPages << '\n';
            std::ofstream settings(output/"metadata.txt",std::ios::app);
            settings << "\ncompare_streaming=" << compareStreaming
                     << "\ncompare_gpu_crowd=" << compareGpu
                     << "\ncompare_gpu_updates=" << compareUpdates
                     << "\ncompare_outdoor=" << outdoor << "\ncompare_depth=" << compareDepth << "\ncompare_occlusion=" << compareOcclusion
                     << "\nvisibility_graphs=" << !graphBake.empty()
                     << "\nindoor_full_view_only=" << (fullViewOnly || !graphBake.empty())
                     << "\nwarmup_completion=untimed GPU fence"
                     << "\ncompleted_frame_timing=simulation/preparation/render plus query scheduling and final GPU drain; excludes presentation"
                     << "\ndepth_comparison_order=rotating per round when enabled\n";
        }
        if (compareDepth && (!renderer.reversedDepthSupported() || variants!=1 || depthMode))
            throw std::runtime_error("Depth comparison requires clip control and no explicit depth/Hi-Z variant");
        if (int(outdoor) + int(compareOcclusion) + int(compareDepth) + int(compareSurfaces) + int(compareStreaming) + int(compareGpu) + int(variants!=1) > 1)
            throw std::runtime_error("Run one renderer comparison at a time");
        std::ofstream throughput(output/"throughput.csv");
        throughput << "round,variant,completed_ms_per_frame\n";
        throughput << std::setprecision(9);
        const std::array<viewer::SceneDepthMode,3> depthModes{viewer::SceneDepthMode::Conventional24,
            viewer::SceneDepthMode::Conventional32,viewer::SceneDepthMode::Reversed32};
        const std::array<const char*,3> depthNames{"depth24","float32","reversed32"};
        for (int variant=0;variant<variants;++variant) {
            const bool enabled = variant!=0;
            selectVariant(renderer,enabled);
            renderer.render(camera,.5,{},.5); checkPopulation(renderer,wounded);
            renderer.writeScreenshot(output / (enabled ? "tree-hiz.ppm" : "baseline.ppm"));
        }
        if (compareGpu) checkGpuViews(renderer,zombies,world,camera,output);
        if (compareUpdates) checkGpuUpdates(renderer,zombies,camera);
        if (compareStreaming) {
            if (!renderer.setPersistentZombieInstances(true)) throw std::runtime_error("Persistent streaming unavailable");
            renderer.render(camera,.5,{},.5);
            checkPopulation(renderer,wounded);
            renderer.writeScreenshot(output / "mapped.ppm");
        }
        if (surfaces || compareSurfaces) {
            if (compareSurfaces) {
                renderer.setSurfaceBuffer(true);
                renderer.render(camera,.5,{},.5);
                checkPopulation(renderer,wounded);
                renderer.writeScreenshot(output / "surface.ppm");
            }
            std::ofstream(output / "metadata.txt",std::ios::app)
                << "surface_triangles=" << renderer.sceneStats().surfaces.actorTriangles << '\n';
        }
        if (outdoor) for (const auto& trial : viewer::trial::outdoorModes) {
            trial.apply(renderer,*ridge);
            renderer.render(camera,.5,{},.5);
            checkPopulation(renderer,wounded);
            renderer.writeScreenshot(output / (std::string(trial.name)+".ppm"));
        }
        if (compareOcclusion) for (std::size_t i=0; i<policies.size(); ++i) {
            renderer.setCameraOcclusion(policies[i]);
            renderer.render(camera,.5,{},.5);
            checkPopulation(renderer,wounded);
            renderer.writeScreenshot(output / (std::string(policyNames[i])+".ppm"));
        }
        const viewer::ZombiePlayer observer{{0,0,halfField+100}};
        auto& clock = viewer::SimulationClock::instance();
        const auto update = [&] {
            clock.advance(dt);
            if (moving) moveCrowd(zombies,clock.seconds(),moving);
            zombies.updateBehavior(dt,observer,world,clock.seconds());
            if (!zombies.behaviors.entries().empty()) throw std::runtime_error("Idle overview unexpectedly activated zombie AI");
        };
        const int order[6][3]={{0,1,2},{2,1,0},{1,2,0},{0,2,1},{2,0,1},{1,0,2}};
        constexpr int warmup = 32;
        Poses finalReference;
        for (int round=0;round<rounds;++round) for (int variant=0;variant<variants;++variant)
        for (int trial=0;trial<trialCount;++trial) {
            const bool enabled = variants>1 && (round+variant)%2 != 0;
            const bool surfaceTrial = compareSurfaces && (round+trial)%2 != 0;
            const bool mapped = compareStreaming && (round+trial)%2 != 0;
            const int mode=compareOcclusion || compareGpu ? order[round%6][trial] : (round+trial)%3;
            std::optional<GpuCrowd> gpu;
            const bool gpuOnly = compareGpu && !compareUpdates && mode==2;
            const bool changed = compareUpdates && mode==2;
            if (compareGpu && mode)
                gpu.emplace(renderer,changed ? GpuCrowd::Mode::UpdateChanged :
                            gpuOnly ? GpuCrowd::Mode::RenderOnly : GpuCrowd::Mode::PublishPoses,warmup+frames);
            const std::string name = outdoor ? viewer::trial::outdoorMode(round,trial).name :
                compareOcclusion ? policyNames[mode] : compareDepth ? depthNames[mode] :
                changed ? "gpu-changed" : gpuOnly ? "gpu-only" : gpu ? "gpu" :
                mapped ? "mapped" : surfaceTrial ? "surface" : enabled ? "tree-hiz" : "baseline";
            if (compareStreaming && !renderer.setPersistentZombieInstances(mapped))
                throw std::runtime_error("Persistent streaming unavailable");
            if (compareSurfaces) renderer.setSurfaceBuffer(surfaceTrial);
            if (compareDepth) renderer.setSceneDepthMode(depthModes[std::size_t(mode)]);
            if (compareOcclusion) renderer.setCameraOcclusion(policies[mode]);
            if (outdoor) viewer::trial::outdoorMode(round,trial).apply(renderer,*ridge);
            selectVariant(renderer,enabled);
            clock.reset();
            for (int i=0;i<warmup;++i) { update(); renderer.updateZombies(zombies); renderer.render(camera,clock.seconds(),{},clock.seconds()); }
            finishWarmup();
            const auto warmupUploads = gpu ? gpu->uploadedActors() : 0;
            const auto blockStart=Clock::now();
            viewer::FrameProfile profile(output/(name+"-round-"+std::to_string(round)+".csv"));
            viewer::frame_stage_profile::Profile stages;
            viewer::frame_stage_profile::Capture capture(compareStreaming || compareGpu ? &stages : nullptr);
            for (int frame=0;frame<frames;++frame) {
                drain(profile,3);
                const auto start=Clock::now(); update(); const auto updated=Clock::now();
                renderer.updateZombies(zombies); const auto prepared=Clock::now();
                profile.beginGpu(); const auto renderStart=Clock::now(); renderer.render(camera,clock.seconds(),{},clock.seconds());
                const auto rendered=Clock::now(); profile.endGpu();
                profile.record({static_cast<std::uint64_t>(frame),milliseconds(renderStart,rendered),
                    milliseconds(start,updated),milliseconds(updated,prepared),0,0});
                if (!gpuOnly) checkPopulation(renderer,wounded);
                if (renderer.zombieRenderStats().mappedInstances != (mapped ? population-wounded : 0))
                    throw std::runtime_error("Unexpected mapped camera count");
                if (moving && (renderer.zombieUpdateStats().bounds != moving ||
                               renderer.zombieUpdateStats().transformOnly != moving))
                    throw std::runtime_error("Unexpected number of updated transforms or bounds");
            }
            drain(profile);
            throughput << round << ',' << name << ',' << milliseconds(blockStart,Clock::now())/frames << '\n' << std::flush;
            auto rendered = renderer.zombieVisibleCount();
            auto triangles = renderer.zombieRenderStats().cameraTriangles;
            if (gpu) {
                const auto expected = changed ? moving : moving ? population : 0;
                if (gpu->uploadedActors() - warmupUploads != expected * frames)
                    throw std::runtime_error("Unexpected GPU actor upload count");
                const auto counts = checkCommands(*gpu,reference,warmup+frames);
                rendered = std::accumulate(counts.camera.begin(),counts.camera.end(),std::size_t(0));
                triangles = counts.triangles;
            }
            if (compareGpu && !round) {
                if (!gpu) finalReference = snapshot(zombies);
                else if (!gpuOnly && finalReference != snapshot(zombies))
                    throw std::runtime_error("GPU final camera pose mismatch");
            }
            viewer::Renderer::checkErrors("100,000 zombie benchmark");
            if (compareStreaming || compareGpu) {
                std::ofstream details(output / (name+"-stages-"+std::to_string(round)+".txt"));
                details << "mapped_instances_per_frame=" << renderer.zombieRenderStats().mappedInstances << '\n';
                if (gpu) details << "uploaded_actors_per_frame=" << (gpu->uploadedActors() - warmupUploads)/frames << '\n';
                stages.print(details,frames);
                if (!round) renderer.writeScreenshot(output / (name+"-end.ppm"));
            }
            std::cout << "round=" << round << " variant=" << name << " rendered=" << rendered
                      << " draws=" << renderer.zombieDrawCalls() << " triangles=" << triangles
                      << '\n' << std::flush;
        }
        if (moving) renderer.writeScreenshot(output / "moved.ppm");
        std::cout << "Results: " << output << "; summarize with tools/summarize_render_benchmark.py\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
