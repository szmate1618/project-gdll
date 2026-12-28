#include "renderer.hpp"
#include "gpu_buildings.hpp"
#include "gpu_trees.hpp"
#include "building_appearance.hpp"
#include "outdoor_trials.hpp"
#include "tree_card_trials.hpp"
#include "scenery_occlusion.hpp"
#include "settings_file.hpp"
#include "frame_profile.hpp"
#include "frame_stage_profile.hpp"
#include "file_fingerprint.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"
#include "water_layer.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using Clock = std::chrono::steady_clock;
int width = 1280, height = 720;
constexpr int warmup = 60;

struct View {
    std::string name;
    viewer::Camera camera;
    float forestDistance = 100;
    bool night = false, flashlight = true, flashlightShadows = false, driving = false;
};

struct Window {
    GLFWwindow* handle = nullptr;
    explicit Window(bool compute) {
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW; hardware GPU/display access is required");
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, compute ? 4 : 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        handle = glfwCreateWindow(width, height, "Renderer optimization benchmark", nullptr, nullptr);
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

void waitForGpu() {
    const auto fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!fence) throw std::runtime_error("Cannot fence renderer work");
    glFlush();
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    for (;;) {
        const auto result = glClientWaitSync(fence, 0, 0);
        if (result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED) break;
        if (result == GL_WAIT_FAILED || Clock::now() > deadline) {
            glDeleteSync(fence);
            throw std::runtime_error("Renderer completion fence failed/timed out");
        }
        glfwWaitEventsTimeout(.0005);
    }
    glDeleteSync(fence);
}

std::vector<View> mapViews(const viewer::Model& scene, const viewer::CollisionWorld& world,
                           const viewer::ForestLayer& forest, const std::filesystem::path& cameraFile) {
    std::vector<View> views;
    std::ifstream input(cameraFile);
    int index; std::string id, label; glm::vec3 eye; float yaw, pitch;
    while (input >> index >> id >> label >> eye.x >> eye.y >> eye.z >> label >> yaw >> label >> pitch) {
        viewer::Camera camera; camera.setPosition(eye); camera.setOrientation(yaw, pitch);
        views.push_back({id, camera});
    }
    if (views.empty()) throw std::runtime_error("No benchmark cameras");
    const auto firstForestView = views.front();
    const viewer::OldForestVisibility oldForest(forest.patches);
    for (const auto& view : views) {
        const auto p = view.camera.position();
        const auto ground = world.groundAt(p.x, p.z, scene.boundsMin.y - 100, scene.boundsMax.y + 100, true);
        if (!ground) continue;
        viewer::Camera camera; camera.setPosition({p.x, ground->height + 1.7f, p.z}); camera.setOrientation(180, 0);
        if (!oldForest.rangeAt(camera.position())) continue;
        views.push_back({"old-forest-100m", camera, 100});
        views.push_back({"old-forest-unrestricted", camera, 0});
        break;
    }
    // Derive the street view from the published map frame, retaining the
    // existing building-benchmark camera policy.
    for (const auto& draw : scene.draws) {
        if (draw.name.find("building_") != 0 || draw.name.find("_walls") == std::string::npos) continue;
        const auto& mesh = scene.primitives.at(draw.primitive);
        if (mesh.vertices.empty()) continue;
        glm::vec3 lo(1e20f), hi(-1e20f);
        for (const auto& vertex : mesh.vertices) {
            const glm::vec3 p(draw.transform * glm::vec4(vertex.position, 1));
            lo = glm::min(lo, p); hi = glm::max(hi, p);
        }
        const auto center = (lo + hi) * .5f;
        const auto ground = world.groundAt(center.x, hi.z + 20, scene.boundsMin.y - 100, scene.boundsMax.y + 100, true);
        if (!ground || world.insideBuilding({center.x, ground->height, hi.z + 20}, .3f, 1.8f)) continue;
        viewer::Camera camera; camera.setPosition({center.x, ground->height + 1.7f, hi.z + 20}); camera.setOrientation(-90, 0);
        views.push_back({"town", camera});
        break;
    }
    const auto town = std::find_if(views.begin(), views.end(), [](const auto& view) { return view.name == "town"; });
    if (town == views.end()) throw std::runtime_error("Cannot derive benchmark town camera");
    const auto townView = *town;
    for (const auto& base : {firstForestView, townView}) {
        const auto name = base.name == "town" ? "night-town-" : "night-forest-";
        views.push_back({std::string(name) + "off", base.camera, base.forestDistance, true, false});
        views.push_back({std::string(name) + "on", base.camera, base.forestDistance, true, true});
        views.push_back({std::string(name) + "flashlight-shadows", base.camera, base.forestDistance, true, true, true});
        views.push_back({std::string(name) + "driving-shadows", base.camera, base.forestDistance, true, true, true, true});
    }
    return views;
}

void profileRound(viewer::Renderer& renderer, const viewer::Camera& camera, const std::filesystem::path& output,
                  const std::string& caseName, int round, int frames, bool profileStages, std::ostream& stageOutput,
                  bool walk, bool sweep, std::ofstream& coverage) {
    viewer::FrameProfile profile(output / (caseName + "-round-" + std::to_string(round) + ".csv"));
    viewer::frame_stage_profile::Profile stages;
    struct Decision { float fraction; int lag; bool issued, half, deferred; };
    std::vector<Decision> decisions;
    if (coverage.is_open()) decisions.reserve(frames);
    auto pose = camera;
    for (int frame = 0; frame < frames; ++frame) {
        drain(profile, 3);
        profile.beginGpu();
        const auto start = Clock::now();
        {
            viewer::frame_stage_profile::Capture capture(profileStages ? &stages : nullptr);
            const double seconds = (frame + warmup) / 60.0;
            // The first second warms a stationary view. Drift east at 4 m/s
            // during measurement so a 240-frame run crosses two field updates.
            if (walk) pose.setPosition(camera.position() + glm::vec3(frame/15.f, 0, 0));
            if (sweep) {
                // Tilt up over a second, hold for half a second, then tilt back.
                const float t = std::clamp(std::min(frame,150-frame)/60.f,0.f,1.f);
                pose.setOrientation(camera.yawDegrees(),std::min(camera.pitchDegrees()+90*t,88.f));
            }
            renderer.render(pose, seconds, {}, seconds);
        }
        const auto end = Clock::now();
        profile.endGpu();
        profile.record({static_cast<std::uint64_t>(frame), std::chrono::duration<double, std::milli>(end - start).count(), 0, 0, 0, 0});
        const auto& stats = renderer.sceneStats();
        if (coverage.is_open()) decisions.push_back({stats.terrainCoverage,stats.terrainQueryLag,
            stats.terrainQueryIssued,stats.halfResolutionTerrain,stats.deferredTerrain});
    }
    drain(profile);
    for (std::size_t i = 0; i < decisions.size(); ++i) {
        const auto& d = decisions[i];
        coverage << caseName << ',' << round << ',' << i << ',' << d.deferred << ',' << d.half
                 << ',' << d.fraction << ',' << d.lag << ',' << d.issued << '\n';
    }
    if (profileStages) {
        const auto& sort = stages.stages[std::size_t(viewer::frame_stage_profile::Stage::townSort)];
        if (sort.calls != static_cast<std::uint64_t>(frames))
            throw std::runtime_error("Missing measured opaque-sort samples");
        stageOutput << caseName << ',' << round << ',' << frames << ','
                    << sort.seconds * 1000 / frames << ',' << sort.calls << '\n' << std::flush;
    }
}

struct Capture {
    std::vector<unsigned char> rgb;
    std::vector<float> depth;
    void read() {
        rgb.resize(width*height*3);
        depth.resize(width*height);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
    }
};

bool compareTerrainOrder(std::ostream& out, const std::string& name, int frame, const viewer::Renderer& renderer,
                         const Capture& current, const Capture& reference, bool allowColour = false) {
    int changed = 0, depth = 0, largest = 0;
    if (&current != &reference) {
        for (std::size_t p=0; p<current.depth.size(); ++p) {
            int delta = 0;
            for (int c=0; c<3; ++c)
                delta = std::max(delta,std::abs(current.rgb[3*p+c]-reference.rgb[3*p+c]));
            changed += delta!=0;
            largest = std::max(largest,delta);
            depth += current.depth[p]!=reference.depth[p];
        }
    }
    const auto& stats = renderer.sceneStats();
    out << name << ',' << frame << ',' << renderer.distantCacheStats().refreshed
        << ',' << stats.deferredTerrain << ',' << stats.earlyBuildingDraws << ','
        << renderer.forestStats().volumes << ',' << changed << ',' << largest << ',' << depth << ','
        << stats.earlyTreeDepth << '\n' << std::flush;
    if (!out) throw std::runtime_error("Cannot save colour and depth comparisons");
    return (allowColour || !changed) && !depth;
}

// Balance all six draw orders. Compare the deferred shading option separately
// so that it runs against normal at the same camera in alternating order.
constexpr int terrainSequence[]{0,1,5,2,4,3};
constexpr int shadingIndex = std::size(terrainSequence);
static_assert(std::size(viewer::terrainOrderModes) == shadingIndex+1 &&
              viewer::terrainOrderModes[shadingIndex].order.cards == viewer::TreeCardOrder::BeforeShading);

int positive(const char* text) {
    const auto result = std::stoi(text);
    if (result < 1) throw std::runtime_error("Rounds and frames must be positive");
    return result;
}
} // namespace

int main(int argc, char** argv) {
    bool crops = false, vegetationCache = false, scrubClumps = false, nearScrub = false;
    bool outdoor = false, turn = false, scenery = false, gpuScenery = false;
    bool treeCards = false, shrubCards = false, gpuCards = false, treeWind = false, denseTrees = false;
    bool terrainOrder = false, terrainShading = false;
    bool adaptiveTerrain = false, walk = false, sweep = false;
    std::optional<std::filesystem::path> cacheProfile;
    bool compareDepth = false, throughput = false, distantCache = false, surfaces = false;
    bool buildingAppearance = false, worldShading = false, water = false;
    bool localSun = false;
    auto windows = viewer::WindowGeometry::Procedural;
    std::vector<char*> positional{argv[0]};
    for (int i=1;i<argc;++i) {
        const std::string arg(argv[i]);
        if (arg == "--compare-depth") compareDepth = true;
        else if (arg == "--compare-crops") crops = true;
        else if (arg == "--compare-scrub-clumps") scrubClumps = true;
        else if (arg == "--compare-scrub-near") nearScrub = true;
        else if (arg == "--compare-adaptive-terrain") adaptiveTerrain = true;
        else if (arg == "--terrain-sweep") sweep = true;
        else if (arg == "--terrain-walk") walk = true;
        else if (arg == "--compare-vegetation-cache") vegetationCache = true;
        else if (arg == "--compare-terrain-order" || arg == "--compare-terrain-shading") {
            if (terrainOrder) {
                std::cerr << "Choose one terrain comparison at a time\n";
                return 1;
            }
            terrainOrder = true;
            terrainShading = arg == "--compare-terrain-shading";
        }
        else if (arg == "--compare-outdoor") outdoor = true;
        else if (arg == "--compare-tree-cards") treeCards = true;
        else if (arg == "--compare-shrub-cards") shrubCards = true;
        else if (arg == "--gpu-trees") gpuCards = true;
        else if (arg == "--compare-dense-trees") denseTrees = true;
        else if (arg == "--tree-wind") treeWind = true;
        else if (arg == "--compare-gpu-scenery") gpuScenery = true;
        else if ((arg == "--compare-cached-horizon" || arg == "--compare-scenery-occlusion") && i+1 < argc) {
            scenery = arg == "--compare-scenery-occlusion";
            cacheProfile = argv[++i];
        }
        else if (arg == "--turn") turn = true;
        else if (arg == "--throughput") throughput = true;
        else if (arg == "--distant-cache") distantCache = true;
        else if (arg == "--sun-receiver-culling") localSun = true;
        else if (arg == "--surface-buffer") surfaces = true;
        else if (arg == "--building-appearance") buildingAppearance = true;
        else if (arg == "--mesh-windows") windows = viewer::WindowGeometry::Mesh;
        else if (arg == "--water") water = true;
        else if (arg == "--world-shading-cache") worldShading = true;
        else if (arg == "--1080p") { width = 1920; height = 1080; }
        else positional.push_back(argv[i]);
    }
    argc = int(positional.size()); argv = positional.data();
    if (argc < 7 || argc > 11) {
        std::cerr << "Usage: benchmark_render_wins MAP TREES FORESTS CAMERAS SHADERS OUTPUT [ROUNDS=1] [FRAMES=96] [CASE_FILTER=all] [--profile] [--compare-dense-trees [--tree-wind] [--terrain-walk] | --compare-tree-cards [--gpu-trees] [--tree-wind] | --compare-shrub-cards [--tree-wind] | --compare-gpu-scenery | --compare-depth | --compare-crops | --compare-scrub-clumps [--terrain-walk] | --compare-scrub-near [--compare-scrub-clumps] [--terrain-walk] | --compare-vegetation-cache | --compare-adaptive-terrain [--terrain-walk | --terrain-sweep] | --compare-terrain-order | --compare-terrain-shading | --compare-outdoor | --compare-cached-horizon SETTINGS | --compare-scenery-occlusion SETTINGS] [--turn] [--1080p] [--throughput] [--distant-cache] [--sun-receiver-culling] [--surface-buffer] [--building-appearance] [--mesh-windows] [--world-shading-cache] [--water]\n";
        return 1;
    }
    try {
        const bool scrub = scrubClumps || nearScrub;
        const bool fields = crops || vegetationCache || scrub;
        const bool compareCards = treeCards || shrubCards;
        const bool sceneryTrial = gpuScenery || compareCards || denseTrees;
        const bool computeTrees = gpuScenery || gpuCards || denseTrees;
        if (localSun && outdoor)
            throw std::runtime_error("--compare-outdoor varies sun receiver culling per trial");
        const bool sunReceiverCulling = localSun || terrainOrder || adaptiveTerrain || scrub || sceneryTrial || cacheProfile;
        if (gpuCards && !treeCards) throw std::runtime_error("--gpu-trees requires --compare-tree-cards");
        if (treeWind && !compareCards && !denseTrees) throw std::runtime_error("--tree-wind requires a tree comparison");
        if (sceneryTrial && (int(gpuScenery)+int(treeCards)+int(shrubCards)+int(denseTrees) > 1 ||
                            !throughput || fields || terrainOrder || adaptiveTerrain || cacheProfile ||
                            surfaces || outdoor || compareDepth))
            throw std::runtime_error("Tree or GPU scenery trials need --throughput and a separate forward comparison");
        if (scrub && (crops || vegetationCache || surfaces || turn))
            throw std::runtime_error("Run the scrub comparison separately with forward shading");
        if (sweep && (!adaptiveTerrain || walk || throughput))
            throw std::runtime_error("--terrain-sweep requires a timed adaptive comparison without --terrain-walk");
        if (walk && !denseTrees && ((!adaptiveTerrain && !scrub) || throughput))
            throw std::runtime_error("--terrain-walk requires material, scrub or dense tree trials");
        if (adaptiveTerrain && (terrainOrder || fields || outdoor || compareDepth || cacheProfile || surfaces || turn))
            throw std::runtime_error("Run material trials separately");
        if (terrainOrder && (fields || outdoor || compareDepth || cacheProfile || surfaces))
            throw std::runtime_error("Terrain order requires a separate forward render comparison");
        if ((fields && (outdoor || compareDepth || cacheProfile)) || (crops && vegetationCache))
            throw std::runtime_error("Run crop and vegetation comparisons separately");
        if (worldShading && surfaces) throw std::runtime_error("--world-shading-cache requires forward town shading");
        if ((outdoor && compareDepth) || (turn && (!(outdoor || cacheProfile || vegetationCache || terrainOrder || sceneryTrial) || !throughput)))
            throw std::runtime_error("Turning requires an outdoor, terrain, vegetation or cached horizon throughput comparison");
        viewer::GraphicsSettings graphics;
        if (cacheProfile) {
            if (outdoor || compareDepth || !throughput || width == 1920)
                throw std::runtime_error("Cache comparisons require --throughput and no resolution override");
            const auto saved = viewer::readSettings(*cacheProfile);
            if (!saved || saved->graphics.distantScenery == viewer::distantSceneryDisabledIndex)
                throw std::runtime_error("Expected saved graphics settings with distant scenery enabled");
            graphics = saved->graphics;
            const auto size = viewer::renderResolutions[graphics.resolution];
            width = size.x;
            height = size.y;
            distantCache = true;
        }
        const bool profileStages = argc == 11;
        if (profileStages && std::string(argv[10]) != "--profile")
            throw std::runtime_error("The final optional argument must be --profile");
        if (profileStages && throughput) throw std::runtime_error("Stage profiling requires per-frame timing");
        const int rounds = argc > 7 ? positive(argv[7]) : 1, frames = argc > 8 ? positive(argv[8]) : 96;
        const std::string filter = argc > 9 ? argv[9] : "all";
        const std::filesystem::path shaders(argv[5]), output(argv[6]);
        std::filesystem::create_directories(output);
        auto scene = viewer::loadModel(argv[1]);
        auto trees = viewer::loadTreeLayer(argv[2], argv[1]);
        const auto waterPath = std::filesystem::path(argv[1]).parent_path() / "water.glb";
        if (water) viewer::applyWaterLayer(scene,waterPath,argv[1],&trees);
        const viewer::CollisionWorld world(scene);
        const auto forest = viewer::loadForestLayer(argv[3], argv[1], scene, world, trees);
        auto views = mapViews(scene, world, forest, argv[4]);
        views.erase(std::remove_if(views.begin(), views.end(), [&](const auto& view) {
            return filter != "all" && view.name.find(filter) == std::string::npos;
        }), views.end());
        if (adaptiveTerrain || sceneryTrial)
            views.erase(std::remove_if(views.begin(), views.end(), [](const auto& v) { return v.night; }), views.end());
        if (views.empty()) throw std::runtime_error("CASE_FILTER selected no views");
        std::filesystem::copy_file(argv[4], output / "input-cameras.txt", std::filesystem::copy_options::overwrite_existing);
        Window window(computeTrees);
        std::cout << "GPU " << glGetString(GL_RENDERER) << " | GL " << glGetString(GL_VERSION) << '\n' << std::flush;
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::VehicleLayer emptyCars(physics);
        std::optional<viewer::TerrainHorizon> ridge;
        if (outdoor || cacheProfile || terrainOrder || adaptiveTerrain || scrub || sceneryTrial) ridge.emplace(scene);
        std::optional<viewer::SceneryOcclusion> mask;
        if (scenery) mask.emplace(scene);
        // Match the viewer's render-only finishing step after the geometry
        // queries. Keep the original raw-map benchmark comparable by default.
        if (buildingAppearance) viewer::prepareBuildingAppearance(scene);
        viewer::Renderer renderer(scene, shaders, &trees, nullptr, &forest, nullptr, treeWind, windows);
        const auto buffers = renderer.sceneBufferSizes();
        viewer::Renderer::checkErrors("Scene buffer sizes");
        // Keep the original GPU scenery comparison reproducible. The card
        // comparison exercises both CPU and GPU selection with fitted trees.
        if (gpuScenery) renderer.setTreeCardShape(viewer::TreeCardShape::Split);
        if (fields) {
            viewer::CropRenderOptions options;
            options.scrubClumps = scrubClumps;
            renderer.loadCrops(argv[1], shaders.parent_path() / "assets/crops", scene, options);
        }
        // Keep colour resolution identical across existing comparison modes.
        const bool fixedMaterial = terrainOrder || crops || vegetationCache || outdoor || compareDepth || cacheProfile || sceneryTrial;
        if (fixedMaterial) renderer.setTerrainMaterial(viewer::TerrainMaterial::Full);
        renderer.setWorldShadingCache(worldShading, scene);
        renderer.resize(width, height);
        renderer.setSunReceiverCulling(sunReceiverCulling);
        renderer.setDistantSceneCache(distantCache);
        renderer.setSurfaceBuffer(surfaces);
        if (fields || adaptiveTerrain) {
            renderer.setGroundFog(false);
            renderer.setSky(true);
        }
        if (terrainOrder || adaptiveTerrain || scrub || sceneryTrial) {
            renderer.setTerrainHorizon(&*ridge);
            renderer.setAdaptiveScenery(true);
        }
        if (cacheProfile) {
            renderer.setDistantSceneDistance(viewer::distantSceneryDistances[graphics.distantScenery]);
            renderer.setShadowCasters(graphics.shadowCasters);
            renderer.setSkipHighestDetail(graphics.skipHighestDetail);
            renderer.setAmbientOcclusion(graphics.ambientOcclusion);
        }
        if (compareDepth && !renderer.reversedDepthSupported())
            throw std::runtime_error("Depth comparison requires ARB_clip_control");
        std::optional<viewer::GpuTrees> gpuTrees;
        std::optional<viewer::GpuBuildings> gpuBuildings;
        if (computeTrees) gpuTrees.emplace(renderer);
        using TreeMode = viewer::GpuTrees::Mode;
        if (gpuScenery) gpuBuildings.emplace(renderer);
        const std::array<viewer::SceneDepthMode,3> depthModes{viewer::SceneDepthMode::Conventional24,
            viewer::SceneDepthMode::Conventional32,viewer::SceneDepthMode::Reversed32};
        const std::array<const char*,3> depthNames{"depth24","float32","reversed32"};
        std::ofstream settings(output / "metadata.txt");
        settings << "scenario=render-wins-map-v1\nGPU=" << glGetString(GL_RENDERER) << "\nGL=" << glGetString(GL_VERSION)
                 << "\nresolution=" << width << 'x' << height << "\nrounds=" << rounds << "\nframes=" << frames
                 << "\ncompare_outdoor=" << outdoor << "\nturn=" << turn
                 << "\nsurface_buffer=" << surfaces
                 << "\nbuilding_appearance=" << buildingAppearance
                 << "\nprocedural_windows=" << (windows == viewer::WindowGeometry::Procedural)
                 << "\nscene_mesh_bytes=" << buffers.meshBytes
                 << "\nbuilding_batch_bytes=" << buffers.buildingBatchBytes
                 << "\nbuilding_normal_bytes=" << buffers.buildingNormalBytes
                 << "\nwindow_quad_bytes=" << buffers.windowQuadBytes
                 << "\nworld_shading_cache=" << worldShading
                 << "\ncompare_depth=" << compareDepth << "\nwarmup=" << warmup << "\nprofile_stages=" << profileStages
                 << "\nshader_directory=" << shaders.generic_string()
                 << "\nfiltering=nearest texels and nearest mip levels\ncard_splitting=enabled"
                 << "\ncard_shape=" << (compareCards ? "per-trial" : gpuScenery ? "split" : "outline")
                 << "\nsun_resolution=" << renderer.sunShadowResolution()
                 << "\nworkload=map with " << (walk ? "eastward camera drift" : sweep ? "pitch sweep" : "fixed position")
                 << "; no AI/audio/player updates/dynamic physics/presentation"
                 << "\nclock=deterministic 60 Hz animation and scenery cache; no simulation steps"
                 << "\ndistant_cache=" << distantCache
                 << "\ncompare_cached_horizon=" << (cacheProfile && !scenery) << "\ncompare_scenery_occlusion=" << scenery
                 << "\ncache_distance=" << renderer.distantSceneDistance()
                 << "\nshadow_casters=" << int(renderer.shadowCasters())
                 << "\nskip_highest_detail=" << renderer.skipHighestDetail()
                 << "\nambient_occlusion=" << renderer.ambientOcclusionEnabled()
                 << "\nambient_occlusion_quality=" << viewer::ambientOcclusionNames.at(static_cast<int>(renderer.ambientOcclusionQuality()))
                 << "\ntiming=" << (throughput ? "completed block wall time including final GPU fence" :
                                    "asynchronous GPU timestamps; max four frames in flight; waits outside CPU timers")
                 << "\ndriving=prototype vehicle below camera; occupancy suppresses held flashlight; headlights retained"
                 << "\nmap_sha256=" << viewer::fileSha256(argv[1]) << "\ntrees_sha256=" << viewer::fileSha256(argv[2])
                 << "\nforests_sha256=" << viewer::fileSha256(argv[3]) << '\n';
        if (!outdoor) settings << "sun_receiver_culling=" << sunReceiverCulling << '\n';
        if (!adaptiveTerrain) settings << "terrain_material=" << (fixedMaterial ? "full" : "adaptive") << '\n';
        if (gpuScenery) {
            settings << "compare_gpu_scenery=1\nterrain_horizon=1\nadaptive_scenery=1\n";
            for (const auto* file : {"scenery_trees.comp","scenery_buildings.comp","scenery_depth.comp"})
                settings << "sha256 " << file << ' ' << viewer::fileSha256(shaders/file) << '\n';
        }
        if (compareCards || denseTrees) {
            settings << "compare_tree_cards=" << treeCards << "\ncompare_shrub_cards=" << shrubCards
                     << "\ngpu_trees=" << computeTrees << "\ntree_wind=" << treeWind
                     << "\ncompare_dense_trees=" << denseTrees
                     << "\nterrain_horizon=1\nadaptive_scenery=1\n";
            if (denseTrees) settings << "east_m_per_s=" << (walk ? 4 : 0) << '\n';
            if (computeTrees) settings << "sha256 scenery_trees.comp " << viewer::fileSha256(shaders/"scenery_trees.comp") << '\n';
        }
        if (water) settings << "water_sha256=" << viewer::fileSha256(waterPath) << '\n';
        if (buffers.windowQuadBytes) settings << "sha256 window.vert " << viewer::fileSha256(shaders/"window.vert") << '\n';
        if (fields)
            for (const auto* file : {"crop.vert","scrub_depth.frag"})
                settings << "sha256 " << file << ' ' << viewer::fileSha256(shaders/file) << '\n';
        for (const auto* file : {"basic.vert", "basic.frag", "sun_depth.vert", "sun_depth.frag"})
            settings << "sha256 " << file << ' ' << viewer::fileSha256(shaders / file) << '\n';
        std::ofstream completed;
        if (throughput) {
            completed.open(output / "throughput.csv");
            if (!completed) throw std::runtime_error("Cannot write completed-frame timings");
            completed << "view,round,completed_ms_per_frame\n" << std::setprecision(9);
        }
        std::ofstream comparisons, coverage;
        if (gpuScenery) {
            comparisons.open(output/"gpu-scenery.csv");
            if (!comparisons) throw std::runtime_error("Cannot write GPU scenery comparisons");
            comparisons << "view,frame,cache,refresh,full,side,top,sun_trees,building_ranges,outside,hidden,triangles_skipped,rgb_changes,depth_changes\n";
        }
        if (compareCards || denseTrees) {
            comparisons.open(output/"tree-cards.csv");
            if (!comparisons) throw std::runtime_error("Cannot write tree card comparisons");
            comparisons << "view,frame,cache,refresh,full,side,top,sun_trees,triangles";
            if (denseTrees) comparisons << ",gpu_active";
            comparisons << ",rgb_pixels,strong_pixels,mean_abs_rgb,depth_pixels\n";
        }
        if (adaptiveTerrain) settings << "terrain_materials=full,half,adaptive\npitch_sweep=" << sweep
                                      << "\nground_fog=0\nsky=1\n";
        if (scrub) settings << "compare_scrub_clumps=" << scrubClumps << "\ncompare_scrub_near=" << nearScrub << '\n';
        if (adaptiveTerrain || scrub) {
            settings << "terrain_horizon=1\nadaptive_scenery=1\neast_m_per_s=" << (walk ? 4 : 0) << '\n';
            if (!throughput) {
                coverage.open(output / "coverage.csv");
                if (!coverage) throw std::runtime_error("Cannot record terrain coverage");
                coverage << "view,round,frame,deferred,half,fraction,result_age,issued\n";
            }
        }
        bool mismatch = false;
        if (outdoor) {
            comparisons.open(output/"outdoor.csv");
            if (!comparisons) throw std::runtime_error("Cannot write outdoor comparisons");
            comparisons << "view,mode,pose,hidden_batches,sun_trees,deferred,color_differences,depth_differences\n";
        }
        if (terrainOrder || adaptiveTerrain || nearScrub) {
            if (terrainOrder) settings << "compare_terrain_order=1\ncompare_terrain_shading=" << terrainShading
                     << "\nterrain_horizon=1\nadaptive_scenery=1\n";
            comparisons.open(output/(nearScrub ? "scrub-near.csv" : adaptiveTerrain ? "terrain-materials.csv" : "terrain-order.csv"));
            if (!comparisons) throw std::runtime_error("Cannot write colour and depth comparisons");
            comparisons << "view,frame,cache_refresh,deferred,building_calls_before_terrain,forest_volumes,rgb_pixels,max_channel_change,depth_pixels,early_tree_depth\n";
        }
        if (fields) settings << "compare_crops=" << crops << "\ncompare_vegetation_cache=" << vegetationCache
                            << "\nground_fog=0\nsky=1\ncrop_roofs=trilinear\ncrops_sha256="
                            << viewer::fileSha256(std::filesystem::path(argv[1]).parent_path() / "osm/crops.json") << '\n';
        std::ofstream counters(output / "geometry.csv");
        counters << "view,round,trees,tree_calls,tree_triangles,town_visible,town_calls,forest_calls,vehicle_calls,cache_capture_calls";
        if (denseTrees) counters << ",gpu_tree_frames,tree_path_changes";
        if (adaptiveTerrain) counters << ",half_resolution_terrain";
        if (fields) counters << ",crop_cells,crop_strips,crop_calls";
        if (scrub) counters << ",near_bushes,far_bushes,merged_bushes,clumps,scrub_triangles";
        if (vegetationCache) counters << ",vegetation_cached,vegetation_refreshed,vegetation_capture_calls";
        counters << '\n';
        std::ofstream stageOutput;
        if (profileStages) {
            stageOutput.open(output / "opaque-sort-stages.csv");
            if (!stageOutput) throw std::runtime_error("Cannot write opaque-sort stage timings");
            stageOutput << "view,round,frames,opaque_sort_ms,sort_calls\n" << std::setprecision(9);
        }
        std::ofstream metadata(output / "views.csv");
        metadata << "view,x,y,z,yaw,pitch,forest_distance,night,flashlight,flashlight_shadows,driving\n";
        for (const auto& view : views) {
            // Each occupied fixture remains alive until this view completes.
            viewer::VehicleLayer cars(physics);
            if (view.driving) cars.add(view.camera.position() - glm::vec3(0, .9f, 0), glm::radians(-view.camera.yawDegrees() - 90));
            renderer.updateVehicles(view.driving ? cars : emptyCars, view.driving ? std::optional<std::size_t>(0) : std::nullopt);
            renderer.setOldForestDistance(view.forestDistance); renderer.setNight(view.night);
            renderer.setFlashlight(view.flashlight); renderer.setFlashlightShadows(view.flashlightShadows);
            const auto p = view.camera.position();
            metadata << view.name << ',' << p.x << ',' << p.y << ',' << p.z << ',' << view.camera.yawDegrees() << ','
                     << view.camera.pitchDegrees() << ',' << view.forestDistance << ',' << view.night << ',' << view.flashlight
                     << ',' << view.flashlightShadows << ',' << view.driving << '\n' << std::flush;
            const auto pose = [&](double seconds) {
                auto camera = view.camera;
                if (denseTrees && walk)
                    camera.setPosition(view.camera.position()+glm::vec3(float(4*seconds),0,0));
                if (turn) camera.setOrientation(camera.yawDegrees()+float(90*seconds),camera.pitchDegrees());
                return camera;
            };
            // On turns, also sample the remaining eleven headings at 30 degree intervals.
            const int checks = ((sceneryTrial || terrainOrder) && turn) || (denseTrees && walk) ? 13 : 2;
            std::vector<Capture> cacheReference(checks);
            using TreeCounts = std::array<std::size_t,5>;
            std::vector<TreeCounts> referenceTrees(checks);
            std::vector<Capture> rectangleReference(gpuCards ? checks : 0), outlineReference(gpuCards ? checks : 0);
            const int modes = denseTrees ? 2 : treeCards ? (gpuCards ? 6 : 3) : (shrubCards || gpuScenery) ? 4 : nearScrub ? 2 : (adaptiveTerrain || scrub) ? 3 :
                terrainOrder ? (terrainShading ? 2 : int(std::size(terrainSequence))) :
                (crops || scenery) ? 2 : (cacheProfile || vegetationCache) ? 4 : outdoor ? 6 : compareDepth ? 3 : 1;
            for (int round = 0; round < rounds; ++round) for (int variant=0;variant<modes;++variant) {
                const int mode=(round+variant)%3;
                if (compareDepth) renderer.setSceneDepthMode(depthModes[std::size_t(mode)]);
                auto caseName = view.name + (compareDepth ? std::string("-")+depthNames[std::size_t(mode)] : "");
                if (compareCards) {
                    const auto trial = viewer::trial::cardTrial(gpuCards,shrubCards,round,variant);
                    renderer.setTreeCardShape(trial.shape,trial.shrubs);
                    if (gpuCards) gpuTrees->setMode(trial.gpu ? TreeMode::Always : TreeMode::Off);
                    renderer.setDistantSceneCache(distantCache);
                    caseName += std::string("-")+trial.name;
                }
                const bool adaptiveTrees = denseTrees && (round+variant)%2;
                if (denseTrees) {
                    renderer.setDistantSceneCache(distantCache);
                    caseName += adaptiveTrees ? "-adaptive" : "-cpu";
                }
                if (gpuScenery) {
                    // Balance each position and each predecessor over four rounds.
                    constexpr int sequence[]{0,1,3,2};
                    constexpr const char* labels[]{"cpu","trees","buildings","both"};
                    const int trial = (sequence[variant]+round)%4;
                    gpuTrees->setMode(trial & 1 ? TreeMode::Always : TreeMode::Off);
                    gpuBuildings->enable(trial & 2);
                    renderer.setDistantSceneCache(distantCache);
                    caseName += std::string("-")+labels[trial];
                }
                if (scrub) {
                    if (nearScrub) {
                        // When both flags are present, keep distant clumps
                        // enabled on both sides of the card comparison.
                        const bool fast = (round+variant)%2;
                        caseName += fast ? "-fast" : "-cards";
                        renderer.setFastScrub(fast);
                    } else {
                        constexpr const char* labels[]{"-bare","-cards","-clumps"};
                        caseName += labels[mode];
                        renderer.setCropsEnabled(mode != 0);
                        renderer.setScrubClumps(mode == 2);
                    }
                    renderer.setDistantSceneCache(distantCache);
                }
                if (crops) {
                    const bool enabled = (round+variant)%2 != 0;
                    caseName += enabled ? "-crops" : "-bare";
                    renderer.setCropsEnabled(enabled);
                    renderer.setDistantSceneCache(distantCache); // Identical refresh phase.
                }
                if (vegetationCache) {
                    constexpr int distances[]{0,10,15,20};
                    const int distance = distances[(round+variant)%modes];
                    caseName += "-veg"+std::to_string(distance);
                    renderer.setVegetationCacheDistance(distance);
                    renderer.setDistantSceneCache(distantCache);
                }
                if (outdoor) {
                    const auto& trial = viewer::trial::outdoorMode(round,variant);
                    trial.apply(renderer,*ridge);
                    caseName += std::string("-")+trial.name;
                }
                if (adaptiveTerrain) {
                    using Mode = viewer::TerrainMaterial;
                    constexpr Mode trials[]{Mode::Full, Mode::Half, Mode::Adaptive};
                    constexpr const char* labels[]{"full", "half", "adaptive"};
                    const int index = (round + variant) % modes;
                    caseName += std::string("-") + labels[index];
                    renderer.setTerrainMaterial(trials[index]);
                    renderer.setDistantSceneCache(distantCache);
                }
                if (terrainOrder) {
                    const int index = terrainShading ? ((round+variant)%2)*shadingIndex :
                                      (round+terrainSequence[variant])%modes;
                    const auto& trial = viewer::terrainOrderModes[index];
                    caseName += std::string("-")+trial.name;
                    renderer.setBeforeTerrain(trial.order);
                    renderer.setDistantSceneCache(distantCache);
                }
                // At a fixed 60 Hz each 15 Hz refresh has three reuse frames.
                // Isolate both phases without introducing test switches in the renderer.
                constexpr int order[]{0,1,3,2};
                constexpr const char* names[]{"off","capture","reuse","both"};
                const int phases = scenery ? (round+variant)%2 : cacheProfile ? (round+order[variant])%4 : 0;
                if (cacheProfile) {
                    if (scenery) {
                        caseName += phases ? "-occlusion" : "-off";
                        renderer.setTerrainHorizon(&*ridge);
                        renderer.setSceneryOcclusion(&*mask,phases ? viewer::SceneryStage::Adaptive : viewer::SceneryStage::Off);
                        renderer.setAdaptiveScenery(true);
                    } else caseName += std::string("-")+names[phases];
                    renderer.setDistantSceneCache(true);
                }
                const auto renderFrame = [&](int frame) {
                    // Both warmup and the untimed replay start at the same
                    // end of the route, without the previous run's history.
                    if (denseTrees && frame == 0)
                        gpuTrees->setMode(adaptiveTrees ? TreeMode::DenseForests : TreeMode::Off);
                    const bool capture = frame%4 == 0;
                    if (cacheProfile && !scenery) renderer.setTerrainHorizon((phases & (capture ? 1 : 2)) ? &*ridge : nullptr);
                    const double seconds = frame/60.;
                    renderer.render(pose(seconds),seconds,{},seconds);
                    if (cacheProfile && !scenery && (!renderer.distantCacheStats().active ||
                                         renderer.distantCacheStats().refreshed != capture))
                        throw std::runtime_error("Cached horizon comparison needs uninterrupted 15 Hz captures");
                };
                for (int frame = 0; frame < warmup; ++frame) {
                    // One full-resolution frame clears adaptive coverage history between trials.
                    if (scrub && frame < 2)
                        renderer.setTerrainMaterial(frame ? viewer::TerrainMaterial::Adaptive : viewer::TerrainMaterial::Full);
                    renderFrame(frame);
                    glfwPollEvents();
                }
                int gpuFrames = 0, pathChanges = 0;
                bool previousGpu = denseTrees && gpuTrees->active();
                waitForGpu(); // Untimed warmup must not spill into measured submission.
                if (throughput) {
                    const auto start = Clock::now();
                    for (int frame = 0; frame < frames; ++frame) {
                        renderFrame(frame + warmup);
                        if (denseTrees) {
                            const bool active = gpuTrees->active();
                            gpuFrames += active;
                            pathChanges += active != previousGpu;
                            previousGpu = active;
                        }
                        glFlush();
                    }
                    waitForGpu();
                    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
                    completed << caseName << ',' << round << ',' << ms / frames << '\n' << std::flush;
                } else {
                    profileRound(renderer, view.camera, output, caseName, round, frames, profileStages,
                                 stageOutput, walk, sweep, coverage);
                }
                if (round == 0) {
                    renderFrame(0);
                    if (worldShading) {
                        const auto& stats = renderer.sceneStats().world;
                        std::cout << caseName << " world_cache candidates=" << stats.candidates
                                  << " walls=" << stats.wallPages << " ground=" << stats.ground << '\n';
                    }
                    if (surfaces) std::cout << caseName << " surface_active=" << renderer.sceneStats().surfaces.active
                        << " terrain=" << renderer.sceneStats().surfaces.terrainDraws
                        << " buildings=" << renderer.sceneStats().surfaces.buildingDraws << '\n';
                    renderer.writeScreenshot(output / (caseName + ".ppm"));
                    if (cacheProfile || vegetationCache || terrainOrder || adaptiveTerrain || nearScrub || sceneryTrial) {
                        // Rewinding forces a refresh in eligible fixed views.
                        // Verify its colour and depth as well as a reuse frame.
                        for (int i=0; i<checks; ++i) {
                            const int sampleFrame = i<2 ? (vegetationCache ? i : 3*i) : 20*(i-1);
                            if (i) renderFrame(sampleFrame);
                            auto& reference = cacheReference[i];
                            Capture sample;
                            auto& current = variant == 0 ? reference : sample;
                            current.read();
                            if (gpuScenery) {
                                gpuTrees->readStats();
                                const auto b = gpuBuildings->readStats();
                                const auto& t = renderer.treeStats();
                                // The CPU and GPU can submit different depth prefixes. The
                                // color geometry, shadow casters and final buffers must agree.
                                const TreeCounts counts{t.fullDetail,t.sideBillboards,t.topBillboards,t.colorTriangles(),
                                                        renderer.sceneStats().sunTrees};
                                if (!variant) referenceTrees[i] = counts;
                                std::size_t rgb = 0, depth = 0;
                                for (std::size_t j=0; j<current.rgb.size(); ++j) rgb += current.rgb[j]!=reference.rgb[j];
                                for (std::size_t j=0; j<current.depth.size(); ++j) depth += current.depth[j]!=reference.depth[j];
                                const auto& cache = renderer.distantCacheStats();
                                comparisons << caseName << ',' << sampleFrame << ',' << cache.active << ',' << cache.refreshed
                                    << ',' << t.fullDetail << ',' << t.sideBillboards << ',' << t.topBillboards
                                    << ',' << counts.back() << ',' << b.tested << ',' << b.outside << ',' << b.hidden
                                    << ',' << b.trianglesSkipped << ',' << rgb << ',' << depth << '\n' << std::flush;
                                if (counts!=referenceTrees[i] || rgb || depth)
                                    throw std::runtime_error("GPU scenery geometry, colour or depth mismatch in "+caseName);
                            } else if (compareCards || denseTrees) {
                                if (gpuTrees) gpuTrees->readStats();
                                if (denseTrees && variant && (current.rgb!=reference.rgb || current.depth!=reference.depth))
                                    throw std::runtime_error("Adaptive tree color/depth mismatch in "+caseName);
                                const auto& t = renderer.treeStats();
                                const TreeCounts counts{t.fullDetail,t.sideBillboards,t.topBillboards,denseTrees ? t.colorTriangles() : t.visible,
                                                        renderer.sceneStats().sunTrees};
                                if (!variant) referenceTrees[i] = counts;
                                if (referenceTrees[i] != counts)
                                    throw std::runtime_error("Tree card visibility mismatch in "+caseName);
                                if (gpuCards) {
                                    const auto trial = viewer::trial::cardTrial(true,false,round,variant);
                                    using S = viewer::TreeCardShape;
                                    auto& cpu = trial.shape==S::Split ? reference : trial.shape==S::Rectangle ?
                                                rectangleReference[i] : outlineReference[i];
                                    if (trial.gpu && (cpu.rgb!=current.rgb || cpu.depth!=current.depth))
                                        throw std::runtime_error("CPU/GPU tree card mismatch in "+caseName);
                                    if (!trial.gpu && variant) cpu = current;
                                }
                                const auto& cache = renderer.distantCacheStats();
                                comparisons << caseName << ',' << sampleFrame << ',' << cache.active << ',' << cache.refreshed
                                    << ',' << t.fullDetail << ',' << t.sideBillboards << ',' << t.topBillboards
                                    << ',' << counts.back() << ',' << t.triangles;
                                if (denseTrees) comparisons << ',' << gpuTrees->active();
                                viewer::trial::cardDifferences(comparisons,reference,current);
                            } else if (terrainOrder || adaptiveTerrain || nearScrub) {
                                mismatch |= !compareTerrainOrder(comparisons, caseName, sampleFrame, renderer, current,
                                                                 reference, adaptiveTerrain);
                            } else if (variant && (current.rgb != reference.rgb || current.depth != reference.depth)) {
                                throw std::runtime_error("Cached color/depth mismatch in " + caseName +
                                                         (i ? " on reuse" : " on refresh"));
                            }
                        }
                    }
                }
                if (gpuTrees && round) gpuTrees->readStats();
                const auto stats = renderer.treeStats();
                counters << caseName << ',' << round << ',' << stats.visible << ',' << stats.drawCalls << ',' << stats.triangles << ','
                         << renderer.sceneStats().visible << ',' << renderer.sceneStats().drawCalls << ',' << renderer.forestStats().drawCalls << ','
                         << renderer.vehicleStats().drawCalls << ',' << renderer.distantCacheStats().drawCalls;
                if (denseTrees) counters << ',' << gpuFrames << ',' << pathChanges;
                if (adaptiveTerrain) counters << ',' << renderer.sceneStats().halfResolutionTerrain;
                if (fields) {
                    const auto& plants = renderer.cropStats();
                    counters << ',' << plants.columns << ',' << plants.strips << ',' << plants.drawCalls;
                    if (scrub) counters << ',' << plants.scrubNear << ',' << plants.scrubFar << ',' << plants.scrubMerged
                                        << ',' << plants.scrubClumps << ',' << plants.scrubTriangles;
                }
                if (vegetationCache) {
                    const auto& layer = renderer.vegetationCacheStats();
                    counters << ',' << layer.active << ',' << layer.refreshed << ',' << layer.drawCalls;
                }
                counters << '\n' << std::flush;
                viewer::Renderer::checkErrors("Renderer optimization benchmark");
                std::cout << "view=" << caseName << " round=" << round << " trees=" << stats.visible
                          << " town_draws=" << renderer.sceneStats().drawCalls << '\n' << std::flush;
            }
            if (outdoor) {
                Capture baseline, current;
                for (int i=0; i<(turn ? 12 : 1); ++i) {
                    auto camera = pose(i/3.);
                    for (const auto& trial : viewer::trial::outdoorModes) {
                        trial.apply(renderer,*ridge);
                        if (distantCache) renderer.setDistantSceneCache(true); // Fresh capture for this pose.
                        renderer.render(camera,0,{},0);
                        current.read();
                        if (&trial == viewer::trial::outdoorModes) baseline = current;
                        std::size_t rgb = 0, depth = 0;
                        for (std::size_t j=0; j<current.rgb.size(); ++j) rgb += current.rgb[j]!=baseline.rgb[j];
                        for (std::size_t j=0; j<current.depth.size(); ++j) depth += current.depth[j]!=baseline.depth[j];
                        const auto& stats = renderer.sceneStats();
                        comparisons << view.name << ',' << trial.name << ',' << i << ',' << stats.horizonBatches
                            << ',' << stats.sunTrees << ',' << stats.deferredTerrain << ',' << rgb << ',' << depth << '\n';
                        mismatch |= rgb || depth;
                    }
                }
                comparisons.flush();
                if (!comparisons) throw std::runtime_error("Cannot save outdoor comparisons");
                viewer::Renderer::checkErrors("Outdoor comparisons");
            } else if (!fields && !terrainOrder && !adaptiveTerrain && !sceneryTrial) {
                renderer.render(view.camera, 0, {}, 0);
                renderer.writeScreenshot(output / (view.name + ".ppm"));
                if (buildingAppearance) {
                    std::vector<float> depth(width*height);
                    glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
                    settings << "depth_sha256 " << view.name << ' ' << viewer::dataSha256({
                        reinterpret_cast<const char*>(depth.data()), depth.size()*sizeof(float)}) << '\n';
                    viewer::Renderer::checkErrors("Building depth capture");
                }
            }
            // Clear the borrowed pointer before destroying this view's car.
            renderer.updateVehicles(emptyCars);
        }
        if (nearScrub && mismatch) throw std::runtime_error("Color/depth differences, see scrub-near.csv");
        if (adaptiveTerrain && mismatch) throw std::runtime_error("Depth differences, see terrain-materials.csv");
        if (mismatch) throw std::runtime_error(terrainOrder ? "Color/depth differences, see terrain-order.csv" :
                                              "Outdoor color/depth differences, see outdoor.csv");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
