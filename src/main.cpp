#include "compressed_map.hpp"
#include "prepared_map.hpp"
#include "crop_cover.hpp"
#include "crop_layer.hpp"
#include "fire_effects.hpp"
#include "spray_paint.hpp"
#include "combat_camera_feedback.hpp"
#include "torch_item.hpp"
#include "zombie_update_profile.hpp"
#include "renderer.hpp"
#include "scene_upload_memory.hpp"
#include "gpu_trees.hpp"
#include "building_appearance.hpp"
#include "night_lighting.hpp"
#include "weather.hpp"
#include "camera_occlusion.hpp"
#include "terrain_horizon.hpp"
#include "scenery_occlusion.hpp"
#include "settings_file.hpp"
#include "window_mode.hpp"
#ifdef GD_VULKAN
#include "vulkan/viewer.hpp"
#endif
#include "boid/bird_flock.hpp"
#include "boid/bird_renderer.hpp"
#include "frame_profile.hpp"
#include "gameplay_walk.hpp"
#include "frame_stage_profile.hpp"
#include "door_layer.hpp"
#include "window_layer.hpp"
#include "window_save.hpp"
#include "player_interaction.hpp"
#include "context_action.hpp"
#include "interaction_camera.hpp"
#include "hand_inventory.hpp"
#include "physics_world.hpp"
#include "box_layer.hpp"
#include "physics_scene.hpp"
#include "doodad_layer.hpp"
#include "doodad_state.hpp"
#include "file_fingerprint.hpp"
#include "physics_impacts.hpp"
#include "vehicle_player.hpp"
#include "water_interaction.hpp"
#include "vehicle_zombie_collision.hpp"
#include "vehicle_placement.hpp"
#include <random>
#include "interior_objects.hpp"
#include "floorplan_layer.hpp"
#include "player_house.hpp"
#include "interior_zombies.hpp"
#include "dog_layer.hpp"
#include "reticle_overlay.hpp"
#include "replay/recorder.hpp"
#include "gui/hud.hpp"
#include "inventory/inventory_config.hpp"
#include "minimap.hpp"
#include "weapons.hpp"
#include "stake_projectiles.hpp"
#include "sword_combat.hpp"
#include "axe_combat.hpp"
#include "crafted_combat.hpp"
#include "grip_placement.hpp"
#include "weapon_accuracy.hpp"
#include "weapon_aim.hpp"
#include "action_selection.hpp"
#include "weapon_switch.hpp"
#include "weapon_reload.hpp"
#include "weapon_overlay.hpp"
#include "player_body.hpp"
#include "player_body_renderer.hpp"
#include "player_body_ik.hpp"
#include "player_fall_pose.hpp"
#include "player_lean.hpp"
#include "player_seated.hpp"
#include "player_model.hpp"
#include "application_paths.hpp"
#include <cstdlib>
#include "player_presentation.hpp"
#include "player_vitals.hpp"
#include "player_medical.hpp"
#include "sleep_treatment.hpp"
#include "melee_combat.hpp"
#include "player_fighting.hpp"
#include "player_kick.hpp"
#include "camera_rig.hpp"
#include "mouse_input.hpp"
#include "collision_debug.hpp"
#include "gpu_timer.hpp"
#include "tree_layer.hpp"
#include "pole_layer.hpp"
#include "guardrail_layer.hpp"
#include "water_layer.hpp"
#include "model_merge.hpp"
#include "forest_layer.hpp"
#include "vegetation_selection.hpp"
#include "zombie_layer.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include "dog_scenario.hpp"
#include "zombie_door_collision.hpp"
#include "zombie_player_collision.hpp"
#include "zombie_park.hpp"
#include "simulation_clock.hpp"
#include "sleep_threat.hpp"
#include "scene_audio.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Options {
    bool vulkan = false;
    std::filesystem::path model = VIEWER_DEFAULT_ASSET;
    std::filesystem::path shaders = VIEWER_SHADER_DIR;
    std::filesystem::path screenshot;
    viewer::replay::Options replay;
    std::filesystem::path doodadSave, windowSave;
    bool noDoodads = false;
    viewer::HudScreen hudScreen = viewer::HudScreen::Gameplay;
    std::filesystem::path trees;
    std::filesystem::path poles;
    std::filesystem::path guardrails;
    std::filesystem::path zombies;
    std::filesystem::path dogs = VIEWER_DOG_ASSETS;
    int dogCount = 0;
    std::filesystem::path scenario;
    bool fullScenarioMovement = false, fixedStep = false;
    int frames = 0;
    viewer::GraphicsSettings graphics;
    std::optional<viewer::OpenGLVersion> openGLOverride;
    std::filesystem::path settingsFile;
    bool hidden = false, allowSoftware = false, selfTest = false, help = false;
    bool fps = false, collisionDebug = false, selfTestFPS = false;
    bool shadows = true;
    bool treeShadows = true;
    bool treeCanopyShading = true;
    bool treeDepthOrdering = true;
    viewer::TreeCardShape treeCardShape = viewer::defaultTreeCardShape;
    bool shrubOutlines = false;
    bool treeNearestFiltering = true;
    float treeBillboardDistance = 100;
    float oldForestDistance = viewer::OldForestVisibility::distance;
    bool night = false;
    viewer::DayNightCycle dayNight;
    bool explicitDayNight = false, explicitWeather = false;
    viewer::WeatherOptions weather;
    bool lightning = true;
    viewer::RainEffects rainEffects;
    bool flashlightDust = true;
    bool streetlights = true;
    bool sky = true;
    bool noBirds = false, explicitBirds = false;
    viewer::BirdFlockSettings birds;
    viewer::AudioOptions audio{VIEWER_AUDIO_DIR};
    viewer::VoiceSettings voice; // Preserve shared multiplayer preferences when the viewer saves settings.
    bool noForests = false;
    bool crops = false;
    viewer::CropRenderOptions cropOptions;
    int vegetationCacheDistance = 0;
    viewer::VegetationSelection vegetation;
    bool noFences = false;
    bool noPoles = false;
    bool noGuardrails = false;
    bool terrainHorizon = true, sunReceiverCulling = true;
    std::optional<bool> deferredTerrain;
    std::optional<viewer::TerrainMaterial> terrainMaterial;
    std::optional<viewer::BeforeTerrain> beforeTerrain;
    bool roofBatching = true;
    bool wallBatching = true;
    bool haze = true;
    bool groundFog = true;
    bool noTrees = false, treeCulling = true, treeCollisions = true, sceneCulling = true;
    bool gpuTrees = false;
    std::optional<viewer::CameraOcclusionMode> cameraOcclusion = viewer::defaultCameraOcclusionMode;
    bool noZombies = false, zombieView = false, explicitZombies = false, zombieCulling = true;
    bool zombiePerceptionStaggering = true;
    bool zombiePerception = true;

    bool noCars = false, vehicleDistanceDetail = true, vehicleInstancing = true;
    bool zombieDistanceDetail = true, zombieShadows = true, profile = false;
    bool persistentZombieInstances = false;
    std::filesystem::path frameProfile;
    viewer::CrowdShading crowdShading = viewer::CrowdShading::OpaqueForward;
    bool surfaceBuffer = false;
    bool flashlightShadows = false;
    std::optional<float> zombieDrawDistance;
    float eyesight = 1.f;
    bool explicitEyesight = false;
    int zombieCount = 1000;
    bool explicitZombieCount = false, explicitZombieRadius = false;
    float zombieRadius = 100.0f;
    std::optional<double> animationTime;
    std::optional<float> benchmarkWalkYaw;
    std::optional<viewer::GameplayWalk::Trial> streetTrial;
    std::optional<int> streetOrder, occlusionOrder, terrainOrder;
    bool sceneryOcclusion=false, scalarScenery=false;
    std::optional<glm::vec2> spawn;
};

Options parseOptions(int argc, char** argv, const std::optional<viewer::Settings>& saved = {}) {
    Options options;
    if (saved) {
        options.graphics = saved->graphics;
        options.audio.gain = saved->audio.volume;
        options.voice = saved->audio.voice;
        options.shadows = saved->graphics.shadowCasters != viewer::ShadowCasters::None;
        options.treeShadows = saved->graphics.shadowCasters >= viewer::ShadowCasters::Trees;
        options.zombieShadows = saved->graphics.shadowCasters >= viewer::ShadowCasters::Npcs;
        options.flashlightShadows = options.shadows;
    }
    bool hasModel = false, explicitCrowdShading = false, explicitWorldShading = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        auto value = [&]() -> std::string {
            if (++i >= argc) throw std::runtime_error("Missing value after " + argument);
            return argv[i];
        };
        if (argument == "--help" || argument == "-h") options.help = true;
        else if (argument == "--renderer") {
            const auto backend = value();
            if (backend != "opengl" && backend != "vulkan")
                throw std::runtime_error("--renderer requires opengl or vulkan");
            options.vulkan = backend == "vulkan";
        }
        else if (argument == "--profile") options.profile = true;
        else if (argument == "--birds") options.explicitBirds = true;
        else if (argument == "--no-birds") options.noBirds = true;
        else if (argument == "--bird-flocks" || argument == "--birds-per-flock") {
            const auto text = value();
            std::size_t used = 0;
            int count;
            const int maximum = argument == "--bird-flocks" ? 64 : 4096;
            const auto message = argument + " requires an integer in [1, " + std::to_string(maximum) + "]";
            try { count = std::stoi(text, &used); }
            catch (const std::exception&) { throw std::runtime_error(message); }
            if (used != text.size() || count < 1 || count > maximum) throw std::runtime_error(message);
            if (argument == "--bird-flocks") options.birds.flockCount = static_cast<std::size_t>(count);
            else options.birds.birdsPerFlock = static_cast<std::size_t>(count);
            options.explicitBirds = true;
        }
        else if (argument == "--hud-screen") {
            const auto screen = value();
            if (screen == "inventory") options.hudScreen = viewer::HudScreen::Inventory;
            else if (screen == "skills") options.hudScreen = viewer::HudScreen::Skills;
            else if (screen == "health") options.hudScreen = viewer::HudScreen::Health;
            else if (screen == "map") options.hudScreen = viewer::HudScreen::Map;
            else if (screen == "crafting") options.hudScreen = viewer::HudScreen::Crafting;
            else if (screen == "settings" || screen == "graphics") options.hudScreen = viewer::HudScreen::Settings;
            else throw std::runtime_error("--hud-screen requires inventory, skills, health, map, crafting or settings");
        }
        else if (argument == "--frame-profile") options.frameProfile = value();
        else if (argument == "--surface-buffer") options.surfaceBuffer = true;
        else if (argument == "--ambient-occlusion")
            options.graphics.ambientOcclusion = viewer::parseAmbientOcclusion(value());
        else if (argument == "--cosmetic-detail") {
            explicitWorldShading = true;
            options.graphics.cosmeticDetail = viewer::parseCosmeticDetail(value());
        }
        else if (argument == "--world-shading-cache" || argument == "--no-world-shading-cache") {
            explicitWorldShading = true;
            options.graphics.cosmeticDetail = argument == "--world-shading-cache"
                ? viewer::CosmeticDetail::Cached : viewer::CosmeticDetail::Full;
        }
        else if (argument == "--visibility-buffer" || argument == "--opaque-crowd" || argument == "--no-opaque-crowd") {
            if (explicitCrowdShading) throw std::runtime_error("Choose only one crowd shading mode");
            explicitCrowdShading = true;
            if (argument == "--visibility-buffer") options.crowdShading = viewer::CrowdShading::TriangleIds;
            if (argument == "--no-opaque-crowd") options.crowdShading = viewer::CrowdShading::Standard;
        }
        else if (argument == "--sun-shadow-resolution") {
            const auto text=value();std::size_t used=0;
            try { options.graphics.sunShadowResolution=std::stoi(text,&used); }
            catch(const std::exception&) { throw std::runtime_error(argument+" requires integer pixels (256..8192)"); }
            if(used!=text.size() || !viewer::validSunShadowResolution(options.graphics.sunShadowResolution))
                throw std::runtime_error(argument+" requires integer pixels (256..8192)");
        }
        else if (argument == "--tree-billboard-distance" || argument == "--old-forest-distance") {
            auto& meters = argument == "--tree-billboard-distance" ? options.treeBillboardDistance : options.oldForestDistance;
            const auto text = value(); std::size_t used = 0;
            try { meters = std::stof(text, &used); }
            catch (const std::exception&) { throw std::runtime_error(argument + " requires nonnegative meters (0 disables)"); }
            if (used != text.size() || !std::isfinite(meters) || meters < 0)
                throw std::runtime_error(argument + " requires nonnegative meters (0 disables)");
        }

        else if (argument == "--no-vehicle-instancing") options.vehicleInstancing = false;
        else if (argument == "--no-cars") options.noCars = true;
        else if (argument == "--no-vehicle-lod") options.vehicleDistanceDetail = false;
        else if (argument == "--no-zombie-lod") options.zombieDistanceDetail = false;
        else if (argument == "--persistent-zombie-instances") options.persistentZombieInstances = true;
        else if (argument == "--flashlight-shadows") options.flashlightShadows = true;
        else if (argument == "--no-flashlight-shadows") options.flashlightShadows = false;
        else if (argument == "--no-zombie-shadows") options.zombieShadows = false;
        else if (argument == "--eyesight") {
            const auto text = value();
            std::size_t used = 0;
            try { options.eyesight = std::stof(text, &used); }
            catch (const std::exception&) { throw std::runtime_error("--eyesight requires a value from 0.25 to 2.0"); }
            if (used != text.size() || !std::isfinite(options.eyesight) ||
                options.eyesight < viewer::PlayerAttributes::minimumEyesight ||
                options.eyesight > viewer::PlayerAttributes::maximumEyesight)
                throw std::runtime_error("--eyesight requires a value from 0.25 to 2.0");
            options.explicitEyesight = true;
        }
        else if (argument == "--zombie-draw-distance") {
            const auto text = value();
            std::size_t used = 0;
            float meters;
            try { meters = std::stof(text, &used); }
            catch (const std::exception&) { throw std::runtime_error("--zombie-draw-distance requires a nonnegative distance in meters"); }
            if (used != text.size() || !std::isfinite(meters) || meters < 0)
                throw std::runtime_error("--zombie-draw-distance requires a nonnegative distance in meters");
            options.zombieDrawDistance = meters;
        }
        else if (argument == "--hidden") options.hidden = true;
        else if (argument == "--fullscreen") options.graphics.windowMode = viewer::WindowMode::Fullscreen;
        else if (argument == "--maximized") options.graphics.windowMode = viewer::WindowMode::Maximized;
        else if (argument == "--windowed") options.graphics.windowMode = viewer::WindowMode::Windowed;
        else if (argument == "--opengl-version") options.openGLOverride = viewer::parseOpenGLVersion(value());
        else if (argument == "--resolution") options.graphics.resolution = viewer::parseRenderResolution(value());
        else if (argument == "--allow-software") options.allowSoftware = true;
        else if (argument == "--self-test-input") options.selfTest = true;
        else if (argument == "--fps") options.fps = true;
        else if (argument == "--night") options.night = true;
        else if (argument == "--time-of-day" || argument == "--day-length") {
            const auto text = value();
            std::size_t used = 0;
            double number;
            const auto message = argument == "--time-of-day"
                ? "--time-of-day requires an hour in [0, 24)"
                : "--day-length requires zero (frozen) or at least one second";
            try { number = std::stod(text, &used); }
            catch (const std::exception&) { throw std::runtime_error(message); }
            if (used != text.size() || !std::isfinite(number) || number < 0.0 ||
                (argument == "--time-of-day" ? number >= 24.0 : number > 0.0 && number < 1.0))
                throw std::runtime_error(message);
            if (argument == "--time-of-day") options.dayNight.startHour = number;
            else options.dayNight.dayLengthSeconds = number;
            options.explicitDayNight = true;
        }
        else if (argument == "--weather") options.explicitWeather = options.weather.changing = true;
        else if (argument == "--no-weather") options.explicitWeather = options.weather.changing = false;
        else if (argument == "--rain") options.weather.rain = true;
        else if (argument == "--no-wet-asphalt") options.rainEffects.wetAsphalt = false;
        else if (argument == "--no-rain-splashes") options.rainEffects.splashes = false;
        else if (argument == "--no-roof-runoff") options.rainEffects.roofRunoff = false;
        else if (argument == "--no-puddles") options.rainEffects.puddles = false;
        else if (argument == "--no-tire-spray") options.rainEffects.tireSpray = false;
        else if (argument == "--no-flashlight-dust") options.flashlightDust = false;
        else if (argument == "--no-lightning") options.lightning = false;
        else if (argument == "--clouds") options.weather.clouds = true;
        else if (argument == "--no-sky") options.sky = false;
        else if (argument == "--no-audio") options.audio.enabled = false;
        else if (argument == "--no-hrtf") options.audio.hrtf = false;
        else if (argument == "--audio-dir") options.audio.directory = value();
        else if (argument == "--no-shadows") options.shadows = false;
        else if (argument == "--no-tree-shadows") options.treeShadows = false;
        else if (argument == "--no-tree-canopy-shading") options.treeCanopyShading = false;
        else if (argument == "--no-haze") options.haze = false;
        else if (argument == "--no-ground-fog") options.groundFog = false;
        else if (argument == "--collision-debug") options.collisionDebug = true;
        else if (argument == "--self-test-fps") options.selfTestFPS = true;
        else if (argument == "--trees") options.trees = value();
        else if (argument == "--poles") options.poles = value();
        else if (argument == "--guardrails") options.guardrails = value();
        else if (argument == "--no-guardrails") options.noGuardrails = true;
        else if (argument == "--no-poles") options.noPoles = true;
        else if (argument == "--tree-wind") options.weather.treeWind = true;
        else if (argument == "--wind-debris") options.weather.windDebris = true;
        else if (argument == "--fog-patches") options.weather.fogPatches = true;
        else if (argument == "--streetlights") options.streetlights = true;
        else if (argument == "--no-streetlights") options.streetlights = false;
        else if (argument == "--forests" || argument == "--forest")
            throw std::runtime_error("--forests was removed; choose --vegetation osm-tuned2, orthophoto, osm, sentinel-astra or none");
        else if (argument == "--vegetation") options.vegetation.select(value());
        else if (argument == "--osm-vegetation")
            throw std::runtime_error("--osm-vegetation was replaced by --vegetation osm");
        else if (argument == "--crops") options.crops = true;
        else if (argument == "--scrub-clumps") options.crops = options.cropOptions.scrubClumps = true;
        else if (argument == "--no-fast-scrub") options.cropOptions.fastScrub = false;
        else if (argument == "--vegetation-cache") {
            const auto distance = value();
            if (distance!="0" && distance!="10" && distance!="15" && distance!="20")
                throw std::runtime_error("--vegetation-cache requires 0, 10, 15 or 20 metres");
            options.vegetationCacheDistance = std::stoi(distance);
        }
        else if (argument == "--no-forests") options.noForests = true;
        else if (argument == "--no-doodads") options.noDoodads = true;
        else if (argument == "--doodad-save") options.doodadSave = value();
        else if (argument == "--window-save") options.windowSave = value();
        else if (argument == "--no-fences") options.noFences = true;
        else if (argument == "--no-roof-batching") options.roofBatching = false;
        else if (argument == "--distant-scene-cache") options.graphics.distantScenery = viewer::distantSceneryShortcutIndex;
        else if (argument == "--predictive-scenery") options.graphics.predictiveScenery = true;
        else if (argument == "--no-predictive-scenery") options.graphics.predictiveScenery = false;
        else if (argument == "--gpu-queue-limit") options.graphics.gpuQueueLimit = viewer::parseGpuQueueLimit(value());
        else if (argument == "--no-wall-batching") options.wallBatching = false;
        else if (argument == "--no-trees") options.noTrees = true;
        else if (argument == "--no-tree-culling") options.treeCulling = false;
        else if (argument == "--gpu-trees") options.gpuTrees = true;
        else if (argument == "--no-tree-depth-ordering") options.treeDepthOrdering = false;
        else if (argument == "--no-tree-card-splitting") options.treeCardShape = viewer::TreeCardShape::Original;
        else if (argument == "--no-tree-card-outlines") options.treeCardShape = viewer::TreeCardShape::Split;
        else if (argument == "--tree-card-outlines") options.treeCardShape = viewer::TreeCardShape::Outline;
        else if (argument == "--tree-card-rectangles") options.treeCardShape = viewer::TreeCardShape::Rectangle;
        else if (argument == "--shrub-outlines") options.shrubOutlines = true;
        else if (argument == "--no-tree-nearest-filtering") options.treeNearestFiltering = false;
        else if (argument == "--no-zombie-culling") options.zombieCulling = false;
        else if (argument == "--no-zombie-staggering") options.zombiePerceptionStaggering = false;
        else if (argument == "--no-zombie-perception") options.zombiePerception = false;
        else if (argument == "--no-town-culling") options.sceneCulling = false;
        else if (argument == "--indoor-occlusion") options.cameraOcclusion = viewer::CameraOcclusionMode::Indoor;
        else if (argument == "--indoor-wall-occlusion") options.cameraOcclusion = viewer::CameraOcclusionMode::IndoorFullView;
        else if (argument == "--no-indoor-wall-occlusion") options.cameraOcclusion.reset();
        else if (argument == "--scenery-occlusion") options.sceneryOcclusion=true;
        else if (argument == "--scalar-scenery-occlusion") options.sceneryOcclusion=options.scalarScenery=true;
        else if (argument == "--terrain-horizon") options.terrainHorizon = true;
        else if (argument == "--no-terrain-horizon") options.terrainHorizon = false;
        else if (argument == "--sun-receiver-culling") options.sunReceiverCulling = true;
        else if (argument == "--no-sun-receiver-culling") options.sunReceiverCulling = false;
        else if (argument == "--deferred-terrain") options.deferredTerrain = true;
        else if (argument == "--no-deferred-terrain") options.deferredTerrain = false;
        else if (argument == "--terrain-material") {
            const auto name = value();
            if (name == "full") options.terrainMaterial = viewer::TerrainMaterial::Full;
            else if (name == "half") options.terrainMaterial = viewer::TerrainMaterial::Half;
            else if (name == "adaptive") options.terrainMaterial = viewer::TerrainMaterial::Adaptive;
            else throw std::runtime_error("--terrain-material requires full, half or adaptive");
        }
        else if (argument == "--before-terrain") {
            const auto name = value();
            const auto& modes = viewer::terrainOrderModes;
            const auto found = std::find_if(std::begin(modes), std::end(modes),
                                            [&](const auto& mode) { return name == mode.name; });
            if (found == std::end(modes))
                throw std::runtime_error("--before-terrain requires normal, buildings, columns, trees, forest, both or shading");
            options.beforeTerrain = found->order;
        }
        else if (argument == "--general-occlusion") options.cameraOcclusion = viewer::CameraOcclusionMode::General;
        else if (argument == "--no-tree-collisions") options.treeCollisions = false;
        else if (argument == "--zombies") { options.zombies = value(); options.explicitZombies = true; }
        else if (argument == "--dogs") options.dogs = value();
        else if (argument == "--dog-count") {
            const auto text = value(); std::size_t used = 0;
            options.dogCount = std::stoi(text, &used);
            if (used != text.size() || options.dogCount < 0 || options.dogCount > static_cast<int>(viewer::maxDogs))
                throw std::runtime_error("--dog-count requires an integer from 0 to " + std::to_string(viewer::maxDogs));
        }
        else if (argument == "--no-dogs") options.dogCount = 0;
        else if (argument == "--fixed-step") options.fixedStep = true;
        else if (argument == "--full-scenario-movement") options.fullScenarioMovement = true;
        else if (argument == "--scenario") {
            if (!options.scenario.empty()) throw std::runtime_error("Repeated --scenario option");
            options.scenario = value();
            if (options.scenario.empty() || options.scenario.string().rfind("--", 0) == 0)
                throw std::runtime_error("--scenario requires a scenario filename");
        }
        else if (argument == "--no-zombies") options.noZombies = true;
        else if (argument == "--zombie-view") { options.zombieView = true; options.explicitZombies = true; }
        else if (argument == "--zombie-count") {
            const auto text = value();
            std::size_t used = 0;
            try { options.zombieCount = std::stoi(text, &used); }
            catch (const std::exception&) { throw std::runtime_error("--zombie-count requires an integer from 1 to 100000"); }
            if (used != text.size() || options.zombieCount < 1 || options.zombieCount > 100000)
                throw std::runtime_error("--zombie-count requires an integer from 1 to 100000");
            options.explicitZombies = true;
            options.explicitZombieCount = true;
        }
        else if (argument == "--zombie-radius" || argument == "--animation-time") {
            const auto text = value();
            std::size_t used = 0;
            double number;
            try { number = std::stod(text, &used); }
            catch (const std::exception&) { throw std::runtime_error(argument + " requires a finite number"); }
            if (used != text.size() || !std::isfinite(number) || number < 0 ||
                (argument == "--zombie-radius" && (number <= 0 || number > 1000)))
                throw std::runtime_error(argument + " requires nonnegative seconds or a radius in (0, 1000] meters");
            if (argument == "--animation-time") options.animationTime = number;
            else {
                options.zombieRadius = static_cast<float>(number);
                options.explicitZombies = true;
                options.explicitZombieRadius = true;
            }
        }
        else if (argument == "--street-trial") {
            const auto name = value();
            const auto& trials = viewer::GameplayWalk::trials;
            const auto found = std::find(trials.begin(), trials.end(), name);
            if (found == trials.end()) throw std::runtime_error("Unknown street trial: " + name);
            options.streetTrial = viewer::GameplayWalk::Trial(found - trials.begin());
        }
        else if (argument == "--benchmark-street-order" || argument == "--benchmark-occlusion-order") {
            const auto order = value();
            if (order.size() != 1 || order.front() < '0' || order.front() > '5')
                throw std::runtime_error(argument + " requires 0 through 5");
            (argument=="--benchmark-street-order" ? options.streetOrder : options.occlusionOrder)=order.front()-'0';
        }
        else if (argument == "--benchmark-terrain-order") {
            const auto order = value();
            if (order != "0" && order != "1") throw std::runtime_error(argument + " requires 0 or 1");
            options.terrainOrder = order.front() - '0';
        }
        else if (argument == "--benchmark-walk") {
            const auto text = value();
            std::size_t used = 0;
            const float yaw = std::stof(text, &used);
            if (used != text.size() || !std::isfinite(yaw) || std::abs(yaw) > 180)
                throw std::runtime_error("--benchmark-walk requires a yaw in [-180, 180]");
            options.benchmarkWalkYaw = yaw;
        }
        else if (argument == "--spawn") {
            auto coordinate = [&]() {
                const auto text = value();
                std::size_t used = 0;
                float number;
                try { number = std::stof(text, &used); }
                catch (const std::exception&) { throw std::runtime_error("--spawn requires finite X and Z coordinates in meters"); }
                if (used != text.size() || !std::isfinite(number))
                    throw std::runtime_error("--spawn requires finite X and Z coordinates in meters");
                return number;
            };
            const float x = coordinate(), z = coordinate();
            options.spawn = glm::vec2(x, z);
            options.fps = true;
        }
        else if (argument == "--replay") options.replay.enabled = true;
        else if (argument == "--no-replay") options.replay.enabled = false;
        else if (argument == "--replay-fps") options.replay.setRate(value());
        else if (argument == "--save-replay") options.replay.saveOnExit(value());
        else if (argument == "--screenshot") options.screenshot = value();
        else if (argument == "--shader-dir") options.shaders = value();
        else if (argument == "--frames") {
            const auto text = value();
            std::size_t used = 0;
            try { options.frames = std::stoi(text, &used); }
            catch (const std::exception&) { throw std::runtime_error("--frames requires a positive integer"); }
            if (used != text.size() || options.frames < 1)
                throw std::runtime_error("--frames requires a positive integer");
        } else if (!argument.empty() && argument[0] == '-') throw std::runtime_error("Unknown option: " + argument);
        else if (hasModel) throw std::runtime_error("Only one model filepath may be supplied");
        else { options.model = argument; hasModel = true; }
    }
    if (options.terrainOrder && (!options.benchmarkWalkYaw || options.deferredTerrain.has_value()))
        throw std::runtime_error("--benchmark-terrain-order requires --benchmark-walk and selects its own terrain mode");
    if (options.occlusionOrder && (!options.benchmarkWalkYaw || options.streetOrder || options.streetTrial))
        throw std::runtime_error("--benchmark-occlusion-order requires --benchmark-walk and selects its own trials");
    if (options.streetOrder && (!options.benchmarkWalkYaw || options.streetTrial))
        throw std::runtime_error("--benchmark-street-order requires --benchmark-walk and selects its own trials");
    if (options.benchmarkWalkYaw) {
        using Walk = viewer::GameplayWalk;
        if (!options.spawn || !options.fixedStep || !options.hidden ||
            options.frames <= Walk::settle || (options.frames-Walk::settle)%Walk::period != 0)
            throw std::runtime_error("--benchmark-walk requires --spawn X Z --hidden --fixed-step and --frames 240, 360, 480, ...");
    }
    if (options.replay.onExit && (!options.replay.enabled.value_or(false) || options.vulkan))
        throw std::runtime_error("--save-replay needs the OpenGL viewer with recording enabled");
    if ((options.hidden || options.selfTest || options.selfTestFPS || !options.screenshot.empty()) && options.frames == 0) options.frames = 3;
    if (options.noTrees && !options.trees.empty())
        throw std::runtime_error("Use either --trees FILE or --no-trees");
    (void)viewer::vegetationPaths(options.vegetation, options.model, VIEWER_FOREST_CONFIG,
                                  options.trees);
    if (options.noPoles && !options.poles.empty())
        throw std::runtime_error("Use either --poles FILE or --no-poles");
    if (options.noGuardrails && !options.guardrails.empty())
        throw std::runtime_error("Use either --guardrails FILE or --no-guardrails");
    if (options.noZombies && options.explicitZombies)
        throw std::runtime_error("Use zombie options or --no-zombies, not both");
    if (options.noBirds && options.explicitBirds)
        throw std::runtime_error("Use bird options or --no-birds, not both");
    if (options.birds.flockCount * options.birds.birdsPerFlock > 65536)
        throw std::runtime_error("Bird population must not exceed 65536");
    if (options.zombieView && options.fps)
        throw std::runtime_error("--zombie-view uses a free-fly overview; omit --fps/--spawn");
    if (options.night && options.explicitDayNight)
        throw std::runtime_error("Use --night for fixed night or --time-of-day/--day-length for the cycle");
    if (options.surfaceBuffer) {
        if (options.graphics.cosmeticDetail == viewer::CosmeticDetail::Cached) {
            if (explicitWorldShading) throw std::runtime_error("Cached cosmetic detail requires forward town shading");
            options.graphics.cosmeticDetail = viewer::CosmeticDetail::Full;
        }
        if (explicitCrowdShading && options.crowdShading != viewer::CrowdShading::Standard)
            throw std::runtime_error("--surface-buffer replaces crowd-only shading");
        options.crowdShading = viewer::CrowdShading::Standard;
    }
    return options;
}

void printHelp() {
    std::cout << "Usage: godollo_viewer [map.glb.gdmap|model.glb|model.glb.zst|model.gltf] [options]\n"
              << "Default model: " << VIEWER_DEFAULT_ASSET << "\n\n"
              << "W/S forward/back, A/D strafe, Q/E down/up, mouse look, Shift faster\n"
              << "Slot 0 or held Alt: Object handling; hold left to drag, release to drop; right-drag rotates the held object\n"
              << "Object handling: mouse moves the held object; WASD moves the grip; F charges a throw or pushes objects within reach\n"
              << "Tap F to drop; hold F and release to throw. Heavy boxes drag; light boxes lift. Door mouse up/down still pushes/pulls\n"
              << "Hotbar: 0 Object handling, 1 Punch, 2 pistol, 3 SMG, 4 shotgun, 5 sniper, 6 HE grenade, 7 Kick, 8 Stake, 9 Axe; R reload; hold left mouse for automatic fire\n"
              << "Combat: hold right mouse on foot to aim. The sniper cycles normal, 10-degree, and 1-degree views\n"
              << "Assign the Laser Sword from F2 Skills. For melee weapons, left click + drag swings and right click thrusts forward\n"
              << "X hold to curl up, Alt handling, Caps Lock vehicle camera, J toggle car radio, K driver horn, Tab Sleep/Inventory cursor, wheel preview action, F throw, G pick up, H pick up and equip, L toggle flashlight, End frame model, Escape mission menu\n\n"
              << "F1 Inventory, F2 Skills, F3 Health, F4 Map, F5 Crafting, F12 Settings, F8 free-fly, F9 FPS walking, F10 collision overlay; Space jump, C prone in FPS\n\n"
              << "  --fps               Start in walking mode\n"
              << "  --renderer MODE     opengl (default) or vulkan (experimental map viewer, build with -DGD_VULKAN=ON)\n"
              << "  --fullscreen        Fill the monitor at its current video mode without a title bar\n"
              << "  --maximized         Maximize the window with its title bar visible (default)\n"
              << "  --windowed          Start in a resizable decorated window\n"
              << "  --opengl-version V  auto (default), 3.3 or 4.3 Core, with fallback to 3.3\n"
              << "  --resolution WxH    960x540, 1280x720 (default) or 1920x1080\n"
              << "  --time-of-day H     Starting hour in [0, 24), default 12 (noon)\n"
              << "  --day-length S      Seconds per full day, default 1200; 0 freezes the hour\n"
              << "  --night             Fixed night with a camera flashlight\n"
              << "  --weather           Change weather over time (default)\n"
              << "  --no-weather        Disable the forecast and keep explicit effects\n"
              << "  --rain              Keep rain on with occasional lightning\n"
              << "  --no-wet-asphalt    Keep asphalt dry during rain\n"
              << "  --no-puddles        Keep wet asphalt without puddles or ripples\n"
              << "  --no-tire-spray     Disable spray behind moving cars\n"
              << "  --no-rain-splashes  Disable ground splashes during rain\n"
              << "  --no-roof-runoff    Disable drips from nearby roof edges\n"
              << "  --no-flashlight-dust Disable floating dust in the flashlight beam\n"
              << "  --no-lightning      Keep rain without lightning or thunder\n"
              << "  --clouds            Enable drifting clouds in the sky\n"
              << "  --no-sky            Use the flat fog color as the background\n"
              << "  --birds             Enable bird flocks even on small test scenes\n"
              << "  --bird-flocks N     Flock count (default 6, max 64)\n"
              << "  --birds-per-flock N Birds per flock (default 192, max 4096; total max 65536)\n"
              << "  --no-birds          Disable automatic bird flocks on town-sized terrain\n"
              << "  --no-audio          Disable playback; AI hearing stays active\n"
              << "  --no-hrtf           Use ordinary positional audio\n"
              << "  --audio-dir DIR     Load PCM16 WAV effects and ambience from DIR\n"
              << "  --no-shadows        Disable sun and flashlight shadows for comparison\n"
              << "  --sun-shadow-resolution N Sunlight shadow-map size in pixels (default "
              << viewer::SunLighting::shadowResolution << ", range 256..8192)\n"
              << "  --no-tree-shadows   Disable tree casting for both lights\n"
              << "  --distant-scene-cache Set the scenery cache to 1 km (default). F7 toggles it, F12 selects the mode\n"
              << "  --[no-]predictive-scenery Look ahead during turns with the adaptive scenery cache (default on)\n"
              << "  --gpu-queue-limit N Limit outstanding GPU frames to 1, 2 or 3 (0 lets the driver decide, default)\n"
              << "  --no-tree-canopy-shading Disable approximate daytime canopy shade\n"
              << "  --no-tree-depth-ordering Keep tree visibility-query order for comparison\n"
              << "  --tree-billboard-distance M Single-card tree LoD beyond M meters (100; 0 disables)\n"
              << "  --old-forest-distance M Visibility radius inside old forests (100; 0 disables)\n"
              << "  --no-haze           Disable atmospheric distance haze for comparison\n"
              << "  --no-ground-fog     Disable the analytical ground mist layer\n"
              << "  --spawn X Z         Start walking near world X/Z in meters\n"
              << "  --collision-debug   Show colliders and ground normal (F10)\n"
              << "  --trees FILE        Load a tree instance JSON explicitly\n"
              << "  --no-trees          Disable individual trees and runtime forests\n"
              << "  --vegetation MODE  Select osm-tuned2 (default), orthophoto, osm, sentinel-astra or none\n"
              << "  --crops             Enable mapped plants and zombie sight cover (tools/prepare_crops.py)\n"
              << "  --scrub-clumps      Enable crops and merge dense distant scrub in daylight\n"
              << "  --no-fast-scrub     Use the original single-pass shrub shader with --crops\n"
              << "  --vegetation-cache M  Cache dense vegetation beyond 10, 15 or 20 m while still (default 0, off)\n"
              << "  --no-forests        Disable runtime forests, keep individual trees\n"
              << "  --no-doodads        Disable streamed forest branches, stones and bottles\n"
              << "  --window-save FILE  Keep opened and broken windows across runs\n"
              << "  --doodad-save FILE  Moved doodad poses (default beside map: .doodads.json)\n"
              << "  --no-fences         Disable fence panels, shadows and collisions\n"
              << "  --poles FILE        Load a mapped pole column JSON explicitly\n"
              << "  --no-poles          Disable pole columns, shadows and collisions\n"
              << "  --tree-wind         Enable wind in nearby trees and shrubs\n"
              << "  --wind-debris       Blow leaves and scraps of paper across the ground\n"
              << "  --fog-patches       Enable drifting patches of ground mist\n"
              << "  --no-streetlights   Disable mapped night lamps (on by default)\n"
              << "  --guardrails FILE   Load a mapped guardrail GLB layer explicitly\n"
              << "  --no-guardrails     Disable guardrail strips, shadows and collisions\n"
              << "  --no-roof-batching  Draw fixed roofs, entrances and balcony railings individually\n"
              << "  --no-wall-batching  Draw simple building walls individually for comparison\n"
              << "  --no-tree-culling   Render all tree instances for comparison\n"
              << "  --no-tree-card-splitting Keep full-width healthy tree cards for comparison\n"
              << "  --gpu-trees         Try OpenGL 4.3 tree selection in dense daylight forests\n"
              << "  --tree-card-outlines Trim transparent canopy corners on full-detail trees (default)\n"
              << "  --no-tree-card-outlines Keep narrow trunks and full-width canopies\n"
              << "  --tree-card-rectangles Crop full-detail canopies to their alpha bounds\n"
              << "  --shrub-outlines    Fit polygons to old-forest shrub masks\n"
              << "  --no-tree-nearest-filtering Restore authored vegetation filtering (usually trilinear)\n"

              << "  --no-vehicle-instancing Draw vehicles individually for comparison\n"
              << "  --no-cars           Disable parked cars and the fallback car\n"
              << "  --no-vehicle-lod    Keep near vehicle meshes and disable their distance cutoff\n"
              << "  --no-zombie-lod     Disable zombie mesh LOD, distance cutoff and stepped animation\n"
              << "  --persistent-zombie-instances  Try direct writes to the distant crowd's camera buffer\n"
              << "  --zombie-draw-distance M Additional camera cutoff at normal FOV (200 m; overview unlimited; 0 disables)\n"
              << "  --eyesight V        Player eyesight from 0.25 to 2.0 (default 1.0)\n"
              << "  --flashlight-shadows Enable nearby flashlight shadows (default off)\n"
              << "  --no-flashlight-shadows Disable nearby flashlight shadows\n"
              << "  --no-zombie-shadows Disable zombie casting for GPU cost comparisons\n"
              << "  --profile           Print frame/GPU/CPU simulation and render timings\n"
              << "  --frame-profile FILE Save per-frame CPU/GPU timing CSV\n"
              << "  --no-zombie-culling Disable zombie camera-frustum culling for comparison\n"
              << "  --no-zombie-staggering Check zombie sight every simulation step\n"
              << "  --no-zombie-perception Skip activation scans, behaviors, sight and hearing\n"
              << "  --no-town-culling   Render all town draw instances for comparison\n"
              << "  --scenery-occlusion Cull hidden distant cache ranges (or --scalar-scenery-occlusion)\n"
              << "  --benchmark-occlusion-order 0..5 Rotate cache culling stages during --benchmark-walk\n"
              << "  --no-terrain-horizon Disable default terrain ridge culling of buildings\n"
              << "  --no-sun-receiver-culling Disable default sunlight receiver culling\n"
              << "  --deferred-terrain / --no-deferred-terrain  Force late terrain shading on or off (default: automatic)\n"
              << "  --terrain-material MODE  Deferred terrain colour resolution (adaptive by default, full or half)\n"
              << "  --before-terrain MODE  shading (default) uses tree depth before shading terrain where eligible\n"
              << "                         normal draws trees after terrain. Other modes are buildings, columns, trees, forest and both\n"
              << "  --benchmark-terrain-order 0|1  Alternate terrain modes every 12 walk frames, starting off or on\n"
              << "  --street-trial NAME  Override combined defaults with control or one isolated trial:\n"
              << "                       clip-overlay, adaptive-scenery, early-crowd, cached-terrain or cache-hud\n"
              << "  --visibility-buffer  Try triangle-ID shading for opaque daylight crowds\n"
              << "  --[no-]opaque-crowd  Specialize opaque daylight zombie shading (default on)\n"
              << "  --surface-buffer     Try shared daylight shading for town, vehicles and actors\n"
              << "  --cosmetic-detail off|low|cached|full  Wall, ground and vehicle finishes (default cached)\n"
              << "  --ambient-occlusion baked-only|baked-cars|balanced|full  Nearby contact shading\n"
              << "  --world-shading-cache / --no-world-shading-cache  Aliases for cached / full\n"
              << "  --benchmark-street-order 0..5  Rotate street trials by gameplay walk block\n"
              << "  --general-occlusion Test nearby opaque map surfaces for camera culling\n"
              << "  --indoor-occlusion  Test streamed interior surfaces and the occupied building shell\n"
              << "  --indoor-wall-occlusion Use whole-wall indoor culling only (default also follows interior doorways)\n"
              << "  --no-indoor-wall-occlusion Disable camera occlusion culling for comparison\n"
              << "  --no-tree-collisions Disable the estimated trunk colliders\n"
              << "  --dogs PATH         Approved dog asset directory\n"
              << "  --dog-count N       Separate dog population, 0.." << viewer::maxDogs << " (default 0)\n"
              << "  --no-dogs           Disable dogs\n"
              << "  --zombies PATH      Load individual animated GLB/glTF files from PATH\n"
              << "  --fixed-step        Advance simulation by 1/60 s per frame (benchmark)\n"
              << "  --benchmark-walk YAW Replay walking and looking around with --spawn, --hidden, --fixed-step and --frames 1080\n"
              << "  --full-scenario-movement  Disable distant traveler approximations\n"
              << "  --scenario FILE     Load zombie groups and density-placed dog packs from TOML\n"
              << "  --zombie-count N    Number of zombies (default 300 in palace gardens, otherwise 1000)\n"
              << "  --zombie-radius M   Use radial placement near spawn/map center (default 100 m)\n"
              << "  --zombie-view       Start with the camera framing the crowd\n"
              << "  --no-zombies        Disable automatic zombies on town-sized terrain\n"
              << "  --animation-time S  Freeze animation at seconds S for repeatable captures\n"
              << "  --self-test-fps     Exercise mode-switch and jump callbacks\n"
              << "  --frames N          Render N frames, then exit\n"
              << viewer::replay::help
              << "  --screenshot FILE   Save a PPM image; defaults to 3 frames\n"
              << "  --hud-screen NAME   Start with inventory, skills, health, map, crafting or settings visible\n"
              << "  --hidden            Hide the window for capture (display still required)\n"
              << "  --allow-software    Permit a CPU OpenGL driver for diagnostics\n"
              << "  --self-test-input   Exercise registered input/resize callbacks\n"
              << "  --shader-dir DIR    Load the viewer shaders from this directory\n";
}

void glfwError(int code, const char* description) {
    std::cerr << "GLFW error " << code << ": " << (description ? description : "unknown") << '\n';
}

struct GLFWLifetime {
    GLFWLifetime() {
        glfwSetErrorCallback(glfwError);
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW. Run from a desktop session with an accessible DISPLAY/XWayland (or configure the native Wayland backend).");
    }
    ~GLFWLifetime() { glfwTerminate(); }
};

struct AppState {
    AppState(const viewer::CollisionWorld& collision, const viewer::Model& model)
        : rig(collision, model.boundsMin, model.boundsMax, 1280.0f / 720.0f), world(collision) { weapons.syncAmmo(inventory); }
    viewer::CameraRig rig;
    viewer::Renderer* renderer = nullptr; // Borrowed displayed poses for chase-camera aim.
    viewer::PlayerInteraction interaction;
    viewer::ContextAction context;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    viewer::PlayerFall fall;
    bool seatDoorHeld = false;
    glm::vec2 seatDoorDrag{};
    bool enterQueued = false;
    viewer::Weapons weapons{VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY, true};
    viewer::PlayerInventory inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_INVENTORY).parent_path());
    viewer::HandInventory handInventory{inventory};
    viewer::ActionSelection actionSelection;
    viewer::WeaponSwitch weaponSwitch;
    viewer::WeaponReload weaponReload;
    viewer::WeaponMotion weaponMotion;
    viewer::WeaponAim weaponAim;
    viewer::CombatCameraFeedback combatCamera;
    std::uint64_t lastMeleeHitEvents = 0;
    viewer::PlayerGaits playerGaits{VIEWER_PLAYER_GAITS};
    std::optional<viewer::PlayerLocomotion> sightGait;
    viewer::PlayerKick kick;
    viewer::SprayEmitter spray;
    viewer::PaintLayer paint;
    std::uint32_t nextBulletHole=1;
    viewer::SwordCombat swordCombat;
    viewer::AxeCombat axeCombat;
    viewer::CraftedCombat craftedCombat;
    viewer::ShotInaccuracy shotInaccuracy;
    viewer::PlayerVitals vitals;
    double lastDamageSeconds = -1;
    viewer::DoorLayer* doors = nullptr;
    viewer::BoxLayer* boxes = nullptr;
    viewer::GroundItems* groundItems = nullptr;
    viewer::PhysicsScene* physicsScene = nullptr;
    viewer::VehicleLayer* cars = nullptr;
    viewer::VehiclePlayer driver;
    const viewer::FloorplanLayer* floorplans = nullptr;
    viewer::PlayerHouseState house;
    const viewer::CollisionWorld& world;
    viewer::ZombieLayer* zombies = nullptr;
    viewer::DogLayer* dogs = nullptr;
    viewer::SceneAudio* audio = nullptr;
    viewer::Grenades* grenades = nullptr;
    viewer::PlayerBody* body = nullptr;
    viewer::MeleeCombat* melee = nullptr;
    double displayedAnimationSeconds = 0.0;
    glm::vec3 boundsMin, boundsMax;
    std::array<bool, GLFW_KEY_LAST + 1> keys{};
    bool proneToggleQueued = false;
    int width = 1280, height = 720;
    glm::ivec2 renderSize{1280,720};
    glm::vec2 cursorFraction{.5f};
    bool capture = true, firstMouse = true, hidden = false;
    bool focused = true, minimized = false;
    bool active() const { return focused && !minimized; }
    bool equipmentCursor = false;
    bool craftingReturnCapture = true, craftingReturnEquipmentCursor = false;
    bool craftingHandling = false; // Keep an existing grip alive after closing its frame.
    bool collisionDebug = false;
    viewer::HudScreen hudScreen = viewer::HudScreen::Gameplay;
    viewer::replay::Recorder* replay = nullptr;
    viewer::Hud* hud = nullptr; // Borrows the graphics-thread HUD.
    viewer::SleepPlan* sleepPlan = nullptr;
    bool flashlight = true;
    bool distantSceneCache = false;
    glm::vec3 playerVelocity{0};
    double lastX = 0, lastY = 0;
    bool temporaryHandling() const {
        const bool crafting = hudScreen == viewer::HudScreen::Crafting ||
            (craftingHandling && (interaction.grabbing() || handInventory.active()));
        return (capture || equipmentCursor) && viewer::hudShowsGameplay(hudScreen) && !driver.occupied() &&
            weapons.slot() != viewer::handlingSlot && (crafting || keys[GLFW_KEY_LEFT_ALT] || keys[GLFW_KEY_RIGHT_ALT]);
    }
    bool handling() const { return weapons.slot() == viewer::handlingSlot || temporaryHandling(); }
    bool handPointer() const {
        return active() && (capture || equipmentCursor) && hudScreen == viewer::HudScreen::Gameplay && handling() &&
            !driver.occupied() && !(sleepPlan && sleepPlan->state().asleep(1));
    }
    bool freehandCursor() const { return capture && handPointer(); }
    bool showHandIcon() const { return handPointer() && !interaction.grabbing(); }
    std::optional<glm::vec3> craftingDirection(std::optional<glm::vec2> releasePointer = {}) const {
        if ((hudScreen != viewer::HudScreen::Crafting && !(equipmentCursor && handling()) && !freehandCursor()) || driver.occupied()) return {};
        if (!releasePointer && capture && !freehandCursor()) return rig.camera().direction();
        return viewer::cursorInteractionDirection(rig.camera(),releasePointer.value_or(cursorFraction),renderSize,{width,height});
    }
    viewer::FirearmSight firearmSight() const {
        const auto& player = rig.player();
        return weaponAim.sight(weapons.equipped().config, glm::length(glm::vec2(playerVelocity.x,playerVelocity.z)),
            player.movementState().posture, player.config(), player.exertion(), &vitals.healthState(),
            rig.camera().viewMode() != viewer::Camera::ViewMode::original);
    }
    viewer::Camera firingCamera() const {
        float distance = 2048;
        if (driver.occupied() && driver.thirdPerson() && renderer) {
            const auto& view = rig.camera();
            if (const auto hit = renderer->traceZombieShot(view.position(),view.direction(),world)) distance = std::min(distance,hit->distance);
            if (const auto hit = renderer->traceDogShot(view.position(),view.direction(),world)) distance = std::min(distance,hit->distance);
        }
        return cars ? driver.firingCamera(*cars, rig.camera(), world, distance) : rig.camera();
    }
    viewer::Camera handlingCamera() const {
        return viewer::interactionCamera(rig.camera(),craftingDirection());
    }
};

viewer::WaterExposure playerWater(const AppState& app) {
    const auto eye = app.driver.occupied() ? app.driver.eyePosition(*app.cars) : app.rig.camera().position();
    return viewer::waterExposure(app.world, eye, app.driver.car());
}

void advanceCraftedAttack(AppState& app, double seconds, float waterSpeed) {
    const auto charge = app.weapons.updateCraftedAttack(app.weapons.craftedMelee(), seconds, waterSpeed,
        app.rig.exertion(), static_cast<std::uint32_t>(std::uint64_t(seconds * 1000)));
    if (charge > 0) app.rig.spendCombatStamina(charge);
}

void emitNoise(AppState& app, const viewer::NoiseEvent& noise) {
    if (app.audio) if (const auto sound = viewer::noiseImpactSound(noise)) app.audio->impact(*sound);
    if (app.zombies) app.zombies->makeNoise(noise);
    if (app.dogs) app.dogs->makeNoise(noise);
    if (app.sleepPlan && app.sleepPlan->state().inSleepSession(1))
        app.sleepPlan->hearNoise(noise, app.rig.camera().position(), viewer::SimulationClock::instance().seconds());
}

void soundHorn(AppState& app) {
    if (!app.cars || !app.capture || app.hudScreen != viewer::HudScreen::Gameplay ||
        app.actionSelection.open() || app.vitals.health() <= 0 || !app.driver.occupied() ||
        app.driver.seat() != 0 || app.driver.busy()) return;
    if (const auto noise = app.cars->pressHorn(*app.driver.car())) emitNoise(app, *noise);
}

void grabDoorFeedback(AppState& app) {
    const auto door = app.interaction.grabbedDoor();
    if (!door) return;
    if (app.audio) app.audio->grabDoor(*app.doors, *door);
}

AppState& state(GLFWwindow* window) { return *static_cast<AppState*>(glfwGetWindowUserPointer(window)); }

void syncCursor(GLFWwindow* window, AppState& app, bool center = false) {
    if (!app.hidden && viewer::syncGameplayCursor(window, app.active() && app.capture && viewer::hudShowsGameplay(app.hudScreen),
                                                  app.handPointer(), app.firstMouse, center)) {
        app.cursorFraction = {.5f, .5f};
        if (app.hud) app.hud->pointerMove(.5f, .5f);
    }
}

void showHudScreen(GLFWwindow* window, viewer::HudScreen screen) {
    auto& app = state(window);
    if (app.hudScreen == screen) return;
    const bool preserveGrip = viewer::hudShowsGameplay(app.hudScreen) && viewer::hudShowsGameplay(screen);
    if (screen == viewer::HudScreen::Crafting) {
        app.craftingReturnCapture = app.capture;
        app.craftingReturnEquipmentCursor = app.equipmentCursor;
        app.capture = false; app.equipmentCursor = true; app.craftingHandling = true;
        while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
            app.rig.camera().cycleViewMode();
    } else if (app.hudScreen == viewer::HudScreen::Crafting) {
        if (app.groundItems) app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
        app.capture = app.craftingReturnCapture;
        const bool holding = app.interaction.grabbing() || app.handInventory.active();
        app.equipmentCursor = app.craftingReturnEquipmentCursor || (!app.capture && preserveGrip && holding);
        app.craftingHandling = preserveGrip && holding;
    }
    app.hudScreen = screen;
    app.enterQueued = false;
    app.interaction.setCraftingMode(screen == viewer::HudScreen::Crafting,app.groundItems);
    if (app.interaction.takeNailDriven() && app.groundItems)
        app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
    if (!preserveGrip) app.keys.fill(false);
    app.proneToggleQueued = false; app.firstMouse = true;
    app.actionSelection.close(); app.weapons.cancelTrigger();
    if (!preserveGrip) {
        app.interaction.cancel();
        app.craftingHandling = screen == viewer::HudScreen::Crafting;
        if (screen != viewer::HudScreen::Crafting) app.equipmentCursor = false;
        if (app.hud) app.hud->cancelPointerInteraction();
    }
    syncCursor(window, app);
}

void framebufferCallback(GLFWwindow* window, int width, int height) {
    auto& app = state(window);
    app.width = width;
    app.height = height;
}

void keyCallback(GLFWwindow* window, int key, int, int action, int modifiers) {
    auto& app = state(window);
    if (app.replay && app.replay->key(key,action,modifiers)) return;
    if (app.sleepPlan && app.sleepPlan->state().asleep(1) && app.hudScreen != viewer::HudScreen::MissionMenu &&
        key != GLFW_KEY_TAB && key != GLFW_KEY_ESCAPE) {
        if (key >= 0 && key <= GLFW_KEY_LAST) app.keys[static_cast<std::size_t>(key)] = false;
        return;
    }
    const bool wasTemporaryHandling = app.temporaryHandling();
    if (key >= 0 && key <= GLFW_KEY_LAST)
        app.keys[static_cast<std::size_t>(key)] = action != GLFW_RELEASE && viewer::hudShowsGameplay(app.hudScreen);
    if (key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT) {
        if (wasTemporaryHandling != app.temporaryHandling()) {
            syncCursor(window, app);
            app.interaction.cancel(); app.weapons.cancelTrigger(); app.actionSelection.close();
            if (app.temporaryHandling()) while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
                app.rig.camera().cycleViewMode();
        }
        if (!app.keys[GLFW_KEY_LEFT_ALT] && !app.keys[GLFW_KEY_RIGHT_ALT]) app.seatDoorHeld = false;
        return;
    }
    if (key == GLFW_KEY_CAPS_LOCK && app.driver.occupied()) {
        if (action == GLFW_PRESS && app.hudScreen == viewer::HudScreen::Gameplay && app.cars)
            app.driver.toggleThirdPerson(*app.cars, app.rig.camera(), app.world);
        return;
    }
    if (key == GLFW_KEY_F && action == GLFW_RELEASE && app.doors && app.boxes) {
        app.interaction.release(viewer::Hand::Throw, app.handlingCamera(), *app.doors, *app.boxes,
            app.world, viewer::SimulationClock::instance().seconds());
        return;
    }
    if (action != GLFW_PRESS) return;
    if (app.hudScreen == viewer::HudScreen::MissionMenu) {
        if (key == GLFW_KEY_ESCAPE && app.hud && app.hud->cancelMissionConfirmation()) return;
        if (key != GLFW_KEY_ESCAPE) {
            if (app.hud) {
                if (key == GLFW_KEY_UP) app.hud->missionMenuKey(viewer::MissionMenuKey::Previous);
                if (key == GLFW_KEY_DOWN) app.hud->missionMenuKey(viewer::MissionMenuKey::Next);
                if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) app.hud->missionMenuKey(viewer::MissionMenuKey::Activate);
            }
            return;
        }
    }
    if ((key >= GLFW_KEY_F1 && key <= GLFW_KEY_F5) || key == GLFW_KEY_F12 ||
        (key == GLFW_KEY_ESCAPE && app.hudScreen != viewer::HudScreen::Gameplay)) {
        constexpr std::array<viewer::HudScreen, 5> screens{viewer::HudScreen::Inventory, viewer::HudScreen::Skills,
            viewer::HudScreen::Health, viewer::HudScreen::Map, viewer::HudScreen::Crafting};
        const auto requested = key == GLFW_KEY_ESCAPE ? viewer::HudScreen::Gameplay :
            key == GLFW_KEY_F12 ? viewer::HudScreen::Settings : screens[key - GLFW_KEY_F1];
        showHudScreen(window, app.hudScreen == requested ? viewer::HudScreen::Gameplay : requested);
        return;
    }
    if (!viewer::hudShowsGameplay(app.hudScreen)) {
        if (app.hud && (app.hudScreen == viewer::HudScreen::Inventory || app.hudScreen == viewer::HudScreen::Skills) &&
            key >= GLFW_KEY_0 && key <= GLFW_KEY_9) app.hud->shortcutKey(key - GLFW_KEY_0);
        return;
    }
    if (key == GLFW_KEY_TAB) {
        app.enterQueued = false;
        app.equipmentCursor = app.capture; app.capture = !app.capture;
        app.firstMouse = true; app.actionSelection.close(); app.weapons.cancelTrigger();
        syncCursor(window, app, app.equipmentCursor && app.hudScreen == viewer::HudScreen::Gameplay);
        return;
    }
    if (key == GLFW_KEY_F7) {
        app.distantSceneCache = !app.distantSceneCache;
        std::cout << "Distant scenery cache: " << (app.distantSceneCache ? "on" : "off") << '\n';
        return;
    }
    if (app.fall.active() && key != GLFW_KEY_C && key != GLFW_KEY_ESCAPE) return;
    if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
        if (app.capture && !app.driver.busy() && !app.actionSelection.open()) app.enterQueued = true;
        return;
    }
    if (key == GLFW_KEY_K && app.driver.occupied()) {
        soundHorn(app); // Keep taps shorter than one physics tick.
        return;
    }
    if (key == GLFW_KEY_J && app.hudScreen == viewer::HudScreen::Gameplay && !app.actionSelection.open()) {
        if (const auto car = app.driver.cabinCar(); car && app.capture && app.cars && app.vitals.health() > 0 &&
            !(app.sleepPlan && app.sleepPlan->state().asleep(1)))
            app.cars->toggleRadio(*car);
        return;
    }
    if (key == GLFW_KEY_F && app.driver.occupied() && app.capture && app.cars && app.vitals.health() > 0 &&
        !app.actionSelection.open() && !app.weaponSwitch.pending() && !app.weaponReload.pending()) {
        if (app.driver.punchWindow(*app.cars,app.world,app.rig.camera().direction())) app.weapons.cancelTrigger();
        return;
    }
    if (app.driver.occupied() && key != GLFW_KEY_ESCAPE &&
        key != GLFW_KEY_LEFT_ALT && key != GLFW_KEY_RIGHT_ALT && key != GLFW_KEY_R &&
        key != GLFW_KEY_GRAVE_ACCENT && !(key >= GLFW_KEY_0 && key <= GLFW_KEY_9)) return;
    if (key == GLFW_KEY_ESCAPE && app.actionSelection.open()) { app.actionSelection.close(); return; }
    if (key == GLFW_KEY_ESCAPE) {
        app.hudScreen = viewer::HudScreen::MissionMenu;
        app.keys.fill(false); app.proneToggleQueued = false;
        app.weapons.cancelTrigger(); app.interaction.cancel(); app.firstMouse = true;
        if (app.hud) app.hud->cancelPointerInteraction();
        if (!app.hidden) glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    else if (key == GLFW_KEY_0 || key == GLFW_KEY_GRAVE_ACCENT || (key >= GLFW_KEY_1 && key <= GLFW_KEY_9)) {
        app.interaction.cancel();
        app.actionSelection.highlight((key == GLFW_KEY_0 || key == GLFW_KEY_GRAVE_ACCENT) ? 0 : key - GLFW_KEY_1 + 1);
        app.weapons.cancelPrimaryTrigger();
    } else if (key == GLFW_KEY_R) {
        if (app.driver.busy() || app.temporaryHandling() || app.weaponSwitch.pending() || app.actionSelection.open() ||
            playerWater(app).submerged()) return;
        if (app.weaponReload.begin(app.weapons, app.inventory, viewer::SimulationClock::instance().seconds()) && app.audio)
            app.audio->reload(app.weapons.slot());
        std::cout << app.weapons.status() << '\n';
    } else if (key == GLFW_KEY_F && (app.capture || app.equipmentCursor)) {
        if (app.weaponSwitch.pending() || app.weaponReload.pending() || app.actionSelection.open()) return;
        if (app.handling()) {
            if (app.doors && app.boxes)
                app.interaction.press(viewer::Hand::Throw, app.handlingCamera(), *app.doors, *app.boxes,
                    app.world, viewer::SimulationClock::instance().seconds(), app.vitals.attributes());
        } else if (app.groundItems && app.groundItems->discard(app.weapons,app.inventory,app.rig.camera(),app.world,app.playerVelocity)) {
            while (app.rig.camera().viewMode()!=viewer::Camera::ViewMode::original) app.rig.camera().cycleViewMode();
            std::cout << "Discarded weapon | " << app.weapons.status() << '\n';
        }
    } else if (key == GLFW_KEY_G && (app.capture || app.equipmentCursor) && app.groundItems) {
        if (app.weaponSwitch.pending() || app.weaponReload.pending() || app.actionSelection.open()) return;
        app.interaction.finishSetGrip();
        if (app.handInventory.pickUp(app.interaction, *app.groundItems, app.weapons, app.handlingCamera(), app.world))
            std::cout << "Acquired item | " << app.weapons.status() << '\n';
    } else if (key == GLFW_KEY_H && (app.capture || app.equipmentCursor) && app.groundItems) {
        if (app.weaponSwitch.pending() || app.weaponReload.pending() || app.actionSelection.open()) return;
        app.interaction.finishSetGrip();
        if (app.handInventory.equip(app.interaction, *app.groundItems, app.weapons, app.handlingCamera(), app.world, app.playerVelocity)) {
            while (app.rig.camera().viewMode()!=viewer::Camera::ViewMode::original) app.rig.camera().cycleViewMode();
            std::cout << "Acquired item | " << app.weapons.status() << '\n';
        }
    } else if (key == GLFW_KEY_L) {
        app.flashlight = !app.flashlight;
        std::cout << "Flashlight: " << (app.flashlight ? "on" : "off") << '\n';
    } else if (key == GLFW_KEY_END) {
        app.weapons.cancelTrigger();
        app.interaction.cancel();
        app.rig.frame(static_cast<float>(std::max(app.width, 1)) / static_cast<float>(std::max(app.height, 1)));
    } else if (key == GLFW_KEY_F8) {
        app.proneToggleQueued = false;
        app.weapons.cancelTrigger();
        app.interaction.cancel();
        app.rig.enterFreeFly();
    } else if (key == GLFW_KEY_F9) {
        app.weapons.cancelTrigger();
        app.interaction.cancel();
        try { app.rig.enterWalking(); }
        catch (const std::exception& error) { std::cerr << "FPS placement failed: " << error.what() << '\n'; }
    } else if (key == GLFW_KEY_F10) {
        app.collisionDebug = !app.collisionDebug;
        std::cout << "Collision overlay: " << (app.collisionDebug ? "on" : "off") << '\n';
    } else if (key == GLFW_KEY_C && app.rig.walking()) {
        app.proneToggleQueued = !app.proneToggleQueued;
    }
}

void hudPointer(GLFWwindow* window, viewer::Hud* hud, double x, double y) {
    int width, height;
    glfwGetWindowSize(window, &width, &height);
    if (width > 0 && height > 0) {
        state(window).cursorFraction = {float(x / width),float(y / height)};
        if (hud) hud->pointerMove(float(x / width), float(y / height));
    }
}
void cursorCallback(GLFWwindow* window, double x, double y) {
    auto& app = state(window);
    if (!app.active()) return;
    if (app.sleepPlan && app.sleepPlan->state().asleep(1) && app.capture && viewer::hudShowsGameplay(app.hudScreen)) { app.firstMouse = true; return; }
    if (app.firstMouse && (app.freehandCursor() || (app.equipmentCursor && app.hudScreen == viewer::HudScreen::Gameplay)))
        viewer::resolveFirstPointerMove(window, x, y);
    if (app.freehandCursor()) hudPointer(window, app.hud, x, y);
    if (!viewer::hudShowsGameplay(app.hudScreen) || !app.capture) {
        hudPointer(window, app.hud, x, y);
        if (app.equipmentCursor && !app.firstMouse &&
            (app.hudScreen != viewer::HudScreen::Crafting || app.interaction.rotating()))
            app.interaction.moveGrip(float(x - app.lastX), float(app.lastY - y));
        app.lastX = x; app.lastY = y; app.firstMouse = false; return;
    }
    if (!app.capture || !viewer::hudShowsGameplay(app.hudScreen)) return;
    if (!app.firstMouse && std::isfinite(x) && std::isfinite(y)) {
        const glm::vec2 drag(static_cast<float>(x - app.lastX), static_cast<float>(app.lastY - y));
        if (app.seatDoorHeld) {
            app.seatDoorDrag += drag;
        } else if (app.weapons.draggingPunch() && !app.handling() && !app.driver.occupied() &&
            !app.actionSelection.open() && !app.weaponSwitch.pending()) {
            app.weapons.dragPunch(drag);
        } else if (viewer::directionalMeleeSlot(app.weapons.slot()) && !app.handling() && !app.driver.occupied() &&
            !app.actionSelection.open() && !app.weaponSwitch.pending() &&
            glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
            app.weapons.directionalMelee().drag(drag);
            const auto now = viewer::SimulationClock::instance().seconds();
            if (app.weapons.slot() == viewer::craftedSlot) {
                app.weapons.setMeleeStrength(app.vitals.attributes().upperBodyMuscleMass());
                advanceCraftedAttack(app, now, playerWater(app).meleeSpeed());
            } else app.weapons.directionalMelee().update(now);
        } else if (app.hudScreen == viewer::HudScreen::Crafting && !app.interaction.rotating())
            app.rig.camera().look(drag.x,drag.y);
        else if (app.handling() && !app.driver.occupied()) app.interaction.look(app.rig.camera(), drag.x, drag.y);
        else app.rig.camera().look(drag.x, drag.y);
    }
    app.lastX = x;
    app.lastY = y;
    app.firstMouse = false;
}

void mouseButtonCallback(GLFWwindow* window, int button, int action, int) {
    auto& app = state(window);
    if (!app.active()) return;
    if (app.sleepPlan && app.sleepPlan->state().asleep(1) && app.capture && viewer::hudShowsGameplay(app.hudScreen)) return;
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE) app.seatDoorHeld = false;
    if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_RELEASE)
        app.weapons.secondaryTrigger(false, viewer::SimulationClock::instance().seconds());
    if (!viewer::hudShowsGameplay(app.hudScreen) || !app.capture || (app.freehandCursor() && !app.actionSelection.open())) {
        if (viewer::hudShowsGameplay(app.hudScreen) && (app.equipmentCursor || app.freehandCursor()) && app.handling() &&
            button == GLFW_MOUSE_BUTTON_RIGHT && app.doors && app.boxes) {
            if (action == GLFW_PRESS)
                app.interaction.press(viewer::Hand::Right, app.handlingCamera(), *app.doors, *app.boxes,
                    app.world, viewer::SimulationClock::instance().seconds());
            else if (action == GLFW_RELEASE)
                app.interaction.release(viewer::Hand::Right, app.handlingCamera(), *app.doors, *app.boxes,
                    app.world, viewer::SimulationClock::instance().seconds());
        }
        double x, y; glfwGetCursorPos(window, &x, &y);
        hudPointer(window, app.hud, x, y);
        if (app.hud) app.hud->pointerButton(button, action == GLFW_PRESS);
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE && app.handInventory.active() && app.groundItems) {
        if (app.hudScreen == viewer::HudScreen::Crafting) {
            app.interaction.endCraftingDrag(app.handlingCamera());
            (void)app.interaction.takeNailDriven();
            app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
            return;
        }
        app.handInventory.release(app.interaction, *app.groundItems, app.weapons); return;
    }
    if (app.handInventory.active() && button != GLFW_MOUSE_BUTTON_RIGHT &&
        !(app.hudScreen == viewer::HudScreen::Crafting && button == GLFW_MOUSE_BUTTON_LEFT)) return;
    if ((button == GLFW_MOUSE_BUTTON_LEFT || button == GLFW_MOUSE_BUTTON_RIGHT) && action == GLFW_RELEASE) {
        if (button == GLFW_MOUSE_BUTTON_LEFT) app.weapons.trigger(false);
        if (app.handling() && !app.weaponSwitch.pending() && app.capture &&
            app.doors && app.boxes) {
            if (button == GLFW_MOUSE_BUTTON_LEFT && app.hudScreen == viewer::HudScreen::Crafting) {
                app.interaction.endCraftingDrag(app.handlingCamera());
                (void)app.interaction.takeNailDriven();
                if (app.groundItems) app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
            } else app.interaction.release(button == GLFW_MOUSE_BUTTON_LEFT ? viewer::Hand::Left : viewer::Hand::Right,
                app.handlingCamera(), *app.doors, *app.boxes, app.world, viewer::SimulationClock::instance().seconds());
        }
        return;
    }
    if (action != GLFW_PRESS || !app.capture || !viewer::hudShowsGameplay(app.hudScreen)) return;
    if (button == GLFW_MOUSE_BUTTON_LEFT && app.actionSelection.open()) {
        const auto actions = viewer::actionShortcuts(app.inventory);
        const auto& item = actions[app.actionSelection.selected()].item;
        const auto target = app.actionSelection.confirm(actions, app.weapons.slot(), app.weapons.equipped().itemId);
        if (target && (!app.driver.occupied() || (!app.driver.busy() && (*target < 4 || *target == viewer::punchSlot))) &&
            app.groundItems && app.weaponSwitch.begin(app.weapons, app.inventory, *app.groundItems, app.rig.camera(),
                app.world, *target, viewer::SimulationClock::instance().seconds(), item)) {
            app.interaction.cancel();
            while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
                app.rig.camera().cycleViewMode();
        }
        return; // Confirmation never fires, punches or grabs an object.
    }
    if (app.fall.active()) return;
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && app.driver.canReachDoor() &&
        (app.keys[GLFW_KEY_LEFT_ALT] || app.keys[GLFW_KEY_RIGHT_ALT])) {
        app.seatDoorHeld = true;
        app.seatDoorDrag = {};
        app.weapons.cancelTrigger();
        return;
    }
    if (app.driver.occupied() && app.weapons.slot() == viewer::punchSlot && button == GLFW_MOUSE_BUTTON_LEFT &&
        app.cars && app.vitals.health() > 0 && !app.weaponSwitch.pending() && !app.weaponReload.pending()) {
        app.driver.punchWindow(*app.cars,app.world,app.rig.camera().direction());
        return;
    }
    if (app.driver.occupied() && (app.driver.busy() || app.weapons.slot() >= 4 || app.weapons.equipped().config.grenade ||
            app.weapons.equipped().config.melee)) return;
    if (app.weaponSwitch.pending() || app.weaponReload.pending()) return;
    if (button == GLFW_MOUSE_BUTTON_RIGHT && !app.handling()) {
        if (app.weapons.slot() == viewer::punchSlot && app.actionSelection.open()) return;
        if (app.weapons.slot() == viewer::punchSlot || app.weapons.equipped().config.grenade || viewer::directionalMeleeSlot(app.weapons.slot()))
            app.weapons.secondaryTrigger(true, viewer::SimulationClock::instance().seconds());
        else if (app.weapons.equipped().owned && app.weapons.equipped().config.hasScope) app.rig.camera().cycleViewMode();
        else if (app.weapons.slot() < 3 && !app.driver.occupied() && !app.actionSelection.open())
            app.weapons.secondaryTrigger(true, viewer::SimulationClock::instance().seconds());
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT && button != GLFW_MOUSE_BUTTON_RIGHT) return;
    if (app.handling()) {
        const auto hand = button == GLFW_MOUSE_BUTTON_LEFT ? viewer::Hand::Left : viewer::Hand::Right;
        if (app.doors && app.boxes && app.interaction.press(hand, app.handlingCamera(), *app.doors, *app.boxes, app.world,
                viewer::SimulationClock::instance().seconds()) &&
            app.interaction.grabbedDoor() && hand == viewer::Hand::Left) {
            grabDoorFeedback(app);
        }
        if (app.interaction.takeNailDriven() && app.groundItems)
            app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
        return;
    }
    app.weapons.trigger(true);
}

void scrollCallback(GLFWwindow* window, double, double y) {
    auto& app = state(window);
    if (!app.active()) return;
    if (viewer::hudShowsGameplay(app.hudScreen) && (app.capture || app.equipmentCursor) &&
        app.handling() && !app.driver.occupied() && !(app.sleepPlan && app.sleepPlan->state().asleep(1)) &&
        app.interaction.adjustDistance(static_cast<float>(y))) return;
    if ((!viewer::hudShowsGameplay(state(window).hudScreen) || !state(window).capture) && state(window).hud) {
        double x, cursorY; glfwGetCursorPos(window, &x, &cursorY);
        hudPointer(window, state(window).hud, x, cursorY);
        state(window).hud->mouseWheel(static_cast<float>(y));
    }
    if (!viewer::hudShowsGameplay(state(window).hudScreen) || !state(window).capture) return;
    if (app.capture) {
        if (std::isfinite(y) && y != 0) {
            app.interaction.cancel();
            app.actionSelection.cycle(y > 0 ? 1 : -1, viewer::actionShortcuts(app.inventory), app.weapons.slot(),
                app.weapons.equipped().itemId);
            app.weapons.cancelPrimaryTrigger();
        }
        return;
    }
    auto& rig = state(window).rig;
    if (!rig.walking()) rig.camera().adjustSpeed(std::pow(1.2f, static_cast<float>(std::clamp(y, -20.0, 20.0))));
}

void updateWindowInput(GLFWwindow* window, AppState& app) {
    app.firstMouse = true;
    if (!app.active()) {
        if (app.hud) app.hud->cancelPointerInteraction();
        app.keys.fill(false);
        app.proneToggleQueued = app.enterQueued = false;
        if (app.groundItems) app.handInventory.release(app.interaction, *app.groundItems, app.weapons);
        else app.interaction.cancel();
        app.weapons.cancelTrigger();
        app.actionSelection.close();
    }
    syncCursor(window, app);
}

void focusCallback(GLFWwindow* window, int focused) {
    auto& app = state(window);
    app.focused = focused != 0;
    if (!app.minimized) updateWindowInput(window, app);
}

void iconifyCallback(GLFWwindow* window, int minimized) {
    auto& app = state(window);
    app.minimized = minimized != 0;
    if (app.focused) updateWindowInput(window, app);
}

// True only for a firearm shot that should pulse the held muzzle light.
bool updateWeapons(AppState& app, double seconds) {
    app.weapons.setMeleeStrength(app.vitals.attributes().upperBodyMuscleMass());
    const bool kicking = app.weapons.slot() == viewer::kickSlot;
    if (!kicking) app.kick.cancel();
    if ((app.driver.occupied() && (app.driver.busy() || app.weapons.slot() >= 4 ||
            app.weapons.equipped().config.grenade || app.weapons.equipped().config.melee)) || !app.capture || app.weaponSwitch.pending() ||
        app.handling() || !app.weapons.equipped().owned ||
        app.rig.player().movementState().vault || (kicking && (!app.rig.walking() || app.vitals.health() <= 0))) {
        app.kick.cancel();
        app.weapons.cancelTrigger();
        return false;
    }
    const auto& config = app.weapons.equipped().config;
    const auto water = playerWater(app);
    if (water.submerged() && !viewer::directionalMeleeSlot(app.weapons.slot()) && app.weapons.slot() != viewer::punchSlot) {
        app.kick.cancel();
        app.weapons.cancelTrigger();
        return false;
    }
    if (config.grenade && (!app.grenades || !app.grenades->canThrow(app.rig.camera().position(), app.world, config.grenade->kind))) {
        app.weapons.cancelTrigger();
        return false;
    }
    if (app.weapons.slot() == viewer::craftedSlot && app.weapons.craftedItem()) {
        advanceCraftedAttack(app, seconds, water.meleeSpeed());
        app.craftedCombat.update(app.weapons.craftedMelee(), *app.weapons.craftedItem(), app.rig.camera(),
            seconds, app.displayedAnimationSeconds, app.world, app.zombies, app.dogs, app.playerVelocity);
        return false;
    }
    if (app.weapons.slot() == viewer::axeSlot) {
        app.weapons.axe().update(seconds,water.meleeSpeed());
        app.axeCombat.update(app.weapons.axe(), app.rig.camera(), seconds, app.displayedAnimationSeconds,
            app.world, app.zombies, app.dogs, app.weapons.meleeItem(), app.playerVelocity);
        return false;
    }
    if (app.weapons.slot() == viewer::swordSlot) {
        app.weapons.sword().update(seconds,water.meleeSpeed());
        app.swordCombat.update(app.weapons.sword(), app.rig.camera(), seconds, app.displayedAnimationSeconds,
            app.world, app.zombies, app.dogs, app.weapons.meleeItem(), app.playerVelocity);
        return false;
    }
    if (kicking) {
        const auto player = app.rig.player().movementState();
        const viewer::PlayerGround ground(app.world, app.floorplans ? &app.floorplans->stairs() : nullptr);
        app.weapons.fireAttempt(seconds, [&] {
            return app.kick.start(app.rig, player, seconds, app.rig.camera().pitchDegrees(), app.playerGaits, ground);
        });
        const auto contact = app.kick.update(seconds, player, ground, app.zombies, app.displayedAnimationSeconds);
        if (contact && app.audio) {
            if (contact->hit) app.audio->impact(contact->impact());
            else app.audio->punchMiss(contact->point);
        }
        return false;
    }
    if (app.weapons.slot() == viewer::punchSlot) {
        app.weapons.fireAttempt(seconds, [&] {
            return app.body && app.melee && viewer::startPlayerPunch(app.rig, *app.body, *app.melee,
                app.rig.camera().direction(), app.world, app.weapons.punchStyle(), app.vitals.healthState(),
                static_cast<std::uint32_t>(std::uint64_t(seconds*1000)));
        });
        return false; // Fists do not create muzzle lights or firearm recoil.
    }
    if (viewer::spraySlot(app.weapons.slot())) return false;
    const auto result = app.weapons.fireAttempt(seconds, app.inventory, app.weaponReload, [&](float power, float massKg) {
        return !config.grenade || app.grenades->throwFrom(app.rig.camera().position(), app.rig.camera().direction(),
            app.playerVelocity, seconds, *config.grenade, massKg, app.world, power);
    });
    if (result == viewer::WeaponFireResult::empty && app.audio) app.audio->emptyClick();
    if (result != viewer::WeaponFireResult::fired) return false;
    const float sway = viewer::sniperSwayScale(glm::length(glm::vec2(app.playerVelocity.x, app.playerVelocity.z)),
        app.rig.player().movementState().posture, app.rig.player().config());
    const auto aim = app.weaponMotion.aimCamera(app.firingCamera(), app.weapons.slot(), seconds, !app.driver.occupied(), sway);
    if (!config.grenade && app.audio) app.audio->shot(app.weapons.slot());
    if (!config.grenade) {
        const auto origin = aim.position();
        const auto sight = app.firearmSight();
        const auto offset = sight.shotOffset(aim, app.shotInaccuracy.sample(sight.spread));
        const auto shotDirection = viewer::inaccurateShotDirection(aim.direction(), offset);
        emitNoise(app, {origin,110});
        for (const auto direction : viewer::weaponShotDirections(config,shotDirection)) {
            const auto dog = app.dogs ? app.dogs->traceShot(origin,direction,app.world,app.displayedAnimationSeconds) : std::nullopt;
            // Keep the nearest species on the ray; a pellet cannot hit both.
            bool nearerZombie = false;
            if (dog && app.zombies) {
                std::vector<std::size_t> ids;
                app.zombies->queryLivingNear(origin,dog->distance+2,ids);
                for (const auto id : ids) {
                    const auto trace = app.zombies->traceShot(id,app.zombies->instances[id],origin,direction,app.displayedAnimationSeconds);
                    if (trace && trace->distance < dog->distance) { nearerZombie = true; break; }
                }
            }
            if (dog && !nearerZombie) app.dogs->damage(dog->dog,config.caliber == viewer::ShotCaliber::high ? .2f : .1f,
                direction*(config.caliber == viewer::ShotCaliber::high ? 6.f : 3.f));
            else if (!app.zombies || !app.zombies->shootWithOcclusion(origin,direction,app.displayedAnimationSeconds,app.world,config.caliber)) {
                const auto impact=app.world.tracePellet(origin,direction,aim.projection(1)[1][1],
                                                        std::uint32_t(std::llround(seconds*60)));
                if (impact.building) app.paint.bullets.insert({*impact.building,app.nextBulletHole++});
            }
        }
    }
    if (!config.grenade) app.weaponMotion.fire(app.weapons.slot(), seconds);
    std::cout << app.weapons.status() << '\n';
    return !config.grenade;
}

void moveCamera(AppState& app, float dt) {
    app.rig.setMovementAttributes(app.vitals.attributes());
    app.rig.setEquipmentMassKg(app.inventory.carriedMassKg());
    if (app.hudScreen != viewer::HudScreen::Crafting && !app.interaction.grabbing() && !app.handInventory.active())
        app.craftingHandling = false;
    if (app.sleepPlan && app.sleepPlan->state().asleep(1)) {
        app.enterQueued = false;
        app.context = {};
        app.rig.restSleeping(dt);
        app.playerVelocity = {};
        return;
    }
    app.rig.setMovementHealth(app.vitals.healthState());
    if (app.keys[GLFW_KEY_K]) soundHorn(app);
    const auto held = [&](int key) { return app.keys[static_cast<std::size_t>(key)] ? 1.0f : 0.0f; };
    const float lean = app.capture && viewer::hudShowsGameplay(app.hudScreen) ? held(GLFW_KEY_E) - held(GLFW_KEY_Q) : 0;
    viewer::FPSInput vehicleInput;
    vehicleInput.yawDegrees = app.rig.camera().yawDegrees();
    vehicleInput.pitchDegrees = app.rig.camera().pitchDegrees();
    if (app.capture && viewer::hudShowsGameplay(app.hudScreen) && !app.interaction.grabbing() && !app.handInventory.active()) {
        vehicleInput.forward = held(GLFW_KEY_W) - held(GLFW_KEY_S);
        vehicleInput.right = held(GLFW_KEY_D) - held(GLFW_KEY_A);
        vehicleInput.jump = app.keys[GLFW_KEY_SPACE];
        vehicleInput.crouch = app.keys[GLFW_KEY_LEFT_CONTROL] || app.keys[GLFW_KEY_RIGHT_CONTROL];
    }
    vehicleInput.curl = app.capture && app.keys[GLFW_KEY_X];
    vehicleInput.toggleProne = app.proneToggleQueued;
    const auto physical = [&](bool launched) {
        if (!app.physics || !app.rig.walking() || (!app.fall.active() && app.vitals.health() <= 0) ||
            !app.fall.input(dt,vehicleInput,launched,app.rig.player(),app.world,app.physics)) return false;
        app.enterQueued = app.proneToggleQueued = app.seatDoorHeld = false;
        app.context = {};
        app.weapons.cancelTrigger();
        app.kick.cancel();
        app.weaponReload.cancel(app.weapons);
        if (app.handInventory.active() && app.groundItems)
            app.handInventory.release(app.interaction,*app.groundItems,app.weapons);
        app.interaction.cancel();
        return true;
    };
    if (physical(false)) return;
    if (!app.driver.canReachDoor() || !app.capture ||
        (!app.keys[GLFW_KEY_LEFT_ALT] && !app.keys[GLFW_KEY_RIGHT_ALT])) app.seatDoorHeld = false;
    if (app.doors && (app.rig.walking() || app.driver.occupied()) && app.vitals.health() > 0 &&
        !app.handInventory.active() && !app.rig.player().movementState().vault) {
        std::optional<viewer::VehicleSeatRef> seat;
        auto camera = app.rig.camera();
        if (const auto car = app.driver.car()) {
            seat = {*car,app.driver.seat()};
            camera.setPosition(app.driver.eyePosition(*app.cars));
            app.context.dragSeatDoor(camera,app.world,*seat,app.seatDoorHeld,app.seatDoorDrag);
            app.seatDoorDrag = {};
        }
        const auto latch = app.context.update(dt,app.enterQueued && app.capture && !app.driver.busy() &&
            app.hudScreen == viewer::HudScreen::Gameplay,camera,*app.doors,app.world,app.interaction,vehicleInput.crouch,
            seat,app.driver.driving());
        if (latch && app.audio) app.audio->grabDoor(*app.doors,*latch);
    } else app.context = {};
    app.enterQueued = false;
    if (app.cars && app.driver.move(dt,vehicleInput,*app.cars,app.rig,app.world,&app.context.vehicle)) {
        app.weapons.cancelTrigger(); app.interaction.cancel(); app.proneToggleQueued = false;
        if (app.context.vehicle.kind == viewer::VehicleUse::launched && physical(true)) return;
        app.playerVelocity = {};
        while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
            app.rig.camera().cycleViewMode();
    }
    if (app.driver.occupied()) {
        const auto eye = app.driver.eyePosition(*app.cars);
        app.rig.restSeated(dt, viewer::vehicleMouthSubmerged(*app.cars, *app.driver.car(), eye));
        if (app.vitals.drown(app.rig.player().drowningDamage())) {
            app.rig.setMovementHealth(app.vitals.healthState());
            app.lastDamageSeconds = viewer::SimulationClock::instance().seconds();
        }
        app.driver.updateCamera(*app.cars, app.rig.camera(), app.world);
        app.driver.updateLean(dt, lean, *app.cars, app.rig.camera(), app.world);
        return;
    }
    const auto& use = app.context.vehicle;
    const auto walk = use.kind == viewer::VehicleUse::enter ? use.walk :
        glm::vec2(held(GLFW_KEY_W) - held(GLFW_KEY_S),held(GLFW_KEY_D) - held(GLFW_KEY_A));
    const bool aiming = app.weapons.aiming();
    const auto landing = app.rig.update(dt, walk.x, walk.y,
                   held(GLFW_KEY_E) - held(GLFW_KEY_Q),
                   !aiming && (app.keys[GLFW_KEY_LEFT_SHIFT] || app.keys[GLFW_KEY_RIGHT_SHIFT]), app.keys[GLFW_KEY_SPACE],
                   app.keys[GLFW_KEY_LEFT_CONTROL] || app.keys[GLFW_KEY_RIGHT_CONTROL], app.proneToggleQueued,
                   aiming ? viewer::aimingMovementScale : app.weapons.swingMovementScale(viewer::SimulationClock::instance().seconds()), lean);
    if (app.rig.player().movementState().vault) app.interaction.cancel();
    if (app.rig.walking() && app.doors && !app.handling()) {
        viewer::FPSInput push;
        push.forward = held(GLFW_KEY_W) - held(GLFW_KEY_S);
        push.run = !aiming && (app.keys[GLFW_KEY_LEFT_SHIFT] || app.keys[GLFW_KEY_RIGHT_SHIFT]);
        app.rig.player().pushObstacles(dt, push, app.world, *app.doors);
    }
    const bool drowning = app.rig.walking() && app.vitals.drown(app.rig.player().drowningDamage());
    if (viewer::receivePlayerLanding(app.vitals, landing) || drowning) {
        app.rig.setMovementHealth(app.vitals.healthState());
        app.lastDamageSeconds = viewer::SimulationClock::instance().seconds();
    }
    app.playerVelocity = app.rig.walking() ? app.rig.player().solvedVelocity() : glm::vec3(0);
    if (dt > 0) app.proneToggleQueued = false;
    app.interaction.setCraftingMode(app.hudScreen == viewer::HudScreen::Crafting,app.groundItems);
    const auto handlingCamera = app.handlingCamera();
    if (app.doors && app.boxes)
        app.interaction.update(handlingCamera, dt, *app.doors, *app.boxes, app.world,
                               viewer::SimulationClock::instance().seconds());
    if (app.interaction.takeNailDriven() && app.groundItems)
        app.handInventory.finishCraftingPlacement(app.interaction,*app.groundItems,app.weapons);
    if (app.groundItems && app.boxes) {
        if (app.handInventory.active() && (!app.handling() || !viewer::hudShowsGameplay(app.hudScreen) || app.actionSelection.open()))
            app.handInventory.release(app.interaction, *app.groundItems, app.weapons);
        else app.handInventory.update(dt, handlingCamera, app.interaction, *app.boxes, *app.groundItems, app.weapons, app.world);
    }
}

// Fixed-step full-body pose, independent of the displayed first-person arms.
std::optional<viewer::PlayerSightPoints> playerSightPose(AppState& app, float seconds) {
    const auto& camera = app.rig.camera();
    if (app.fall.active() || app.driver.occupied() || !app.rig.walking()) {
        app.sightGait.reset();
        if (app.fall.active()) return viewer::playerSightPoints(viewer::physicalPalette(app.fall.pose().parts));
        if (const auto car = app.driver.cabinCar()) {
            const auto& access = app.driver.access();
            const auto eye = viewer::vehicleCabinEye(app.cars->config(*car), app.driver.seat(),
                                                     access.climb ? access.climb->progress : 0);
            const viewer::PlayerSeatFit seat{std::clamp(eye.y + viewer::vehiclePivotHeight - .16f, .88f, 1.21f)};
            return viewer::playerSightPoints(viewer::vehiclePlayerSkinMatrices(
                app.cars->pose(*car), eye, seat, app.driver.seat() == 0, camera.direction(), app.driver.lean(),
                access.strike ? &*access.strike : nullptr));
        }
        return std::nullopt;
    }
    const auto& player = app.rig.player();
    const auto movement = player.movementState();
    const viewer::PlayerGround ground(app.world, app.floorplans ? &app.floorplans->stairs() : nullptr);
    if (!app.sightGait) app.sightGait.emplace(app.playerGaits);
    app.sightGait->update(seconds, movement, ground);
    auto pose = app.sightGait->pose();
    viewer::playerRig::applyKick(pose, app.kick.pose(viewer::SimulationClock::instance().seconds()), ground);
    viewer::PlayerUpperBody upper;
    upper.yawOffset = std::remainder(camera.yawDegrees() - pose.torsoYaw, 360.f);
    upper.pitch = camera.pitchDegrees();
    upper.lean = viewer::playerLeanTransform(movement.feet + glm::vec3(0, player.eyeHeight(), 0),
                                            player.eyeHeight(), movement.bodyYawDegrees, movement.lean);
    return viewer::playerSightPoints(viewer::playerSkinMatrices(pose, upper));
}

void updateZombieBehavior(AppState& app, float seconds, double animationSeconds,
                          viewer::zombie_profile::Profile* profile) {
    const auto& player = app.rig.player();
    const auto& config = player.config();
    const bool physical = app.rig.walking() || app.driver.occupied();
    const float eyeHeight = physical ? player.eyeHeight() : config.eyeHeight;
    const float height = physical ? player.bodyHeight() : config.height;
    const auto eye = app.driver.occupied() ? app.driver.eyePosition(*app.cars) : app.rig.camera().position();
    const auto feet = physical ? player.feet() : eye - glm::vec3(0, eyeHeight, 0);
    if (app.floorplans) app.house.update(feet, viewer::SimulationClock::instance().seconds(), app.floorplans->footprints());
    if (!app.zombies && !app.dogs) return;
    viewer::ZombiePlayer target{feet, eyeHeight, height};
    target.cabinCar = app.driver.cabinCar();
    target.leanOffset = app.driver.occupied() ? eye - feet - glm::vec3(0,eyeHeight,0) :
        app.rig.walking() ? player.leanOffset() : glm::vec3(0);
    target.velocity = app.driver.car() ? app.cars->velocity(*app.driver.car()) : app.playerVelocity;
    target.radius = app.rig.walking() ? player.bodyRadius() : config.radius;
    if (app.rig.walking()) target.collisionBox = player.collisionBox();
    target.house = app.house.house();
    const auto receiveAttack = [&](const auto& hit) {
        const auto pose = app.rig.walking() && !app.driver.occupied() ? viewer::playerHitPose(player) :
            viewer::PlayerHitPose{feet, app.rig.camera().yawDegrees(), eyeHeight, target.leanOffset, 0, config.eyeHeight};
        const auto result = viewer::receivePlayerHit(app.vitals, app.rig, app.body, pose, hit);
        if (result == viewer::PlayerHitResult::ignored) return;
        app.lastDamageSeconds = viewer::SimulationClock::instance().seconds();
        if (result == viewer::PlayerHitResult::blocked) {
            app.combatCamera.deflection(app.lastDamageSeconds);
            if (app.audio) app.audio->impact(viewer::punchImpact(*app.body));
        } else app.combatCamera.receivedHit(hit.direction, app.lastDamageSeconds);
    };
    if (app.dogs) {
        {
            viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::dogScent);
            app.dogs->updateScent(viewer::SimulationClock::instance().seconds(),{{feet,app.vitals.bleeding(),app.house.outside()}});
        }
        {
            viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::dogBehavior);
            app.dogs->updateBehavior(seconds, {target}, app.world, viewer::SimulationClock::instance().seconds(),
                                     app.zombies ? app.zombies->detachedParts() : nullptr);
        }
        for (const auto& hit : app.dogs->attackHits()) receiveAttack(hit);
    }
    viewer::zombie_profile::Capture capture(profile);
    if (app.zombies) {
        const auto sight = app.zombies->perceptionEnabled() ? playerSightPose(app, seconds) : std::nullopt;
        if (sight) target.rigSight = &*sight;
        app.zombies->updateBehavior(seconds, target, app.world, animationSeconds);
    }
    if (app.zombies) for (const auto& hit : app.zombies->attackHits()) receiveAttack(hit);
}

void inputSelfTest(GLFWwindow* window) {
    int originalWidth, originalHeight;
    glfwGetWindowSize(window,&originalWidth,&originalHeight);
    auto& app = state(window);
    // Retrieve the installed callbacks, so this tests the same input path as
    // GLFW events, rather than separate synthetic camera movement code.
    const auto key = glfwSetKeyCallback(window, keyCallback);
    const auto cursor = glfwSetCursorPosCallback(window, cursorCallback);
    const auto mouse = glfwSetMouseButtonCallback(window, mouseButtonCallback);
    const auto resize = glfwSetFramebufferSizeCallback(window, framebufferCallback);
    if (!key || !cursor || !mouse || !resize) throw std::runtime_error("Input callbacks were not registered");
    const auto original = app.rig.camera();
    const auto originalWeapons = app.weapons;
    const auto originalInventory = app.inventory;
    const auto choose = [&](int hotbarSlot) {
        const auto previous = app.weapons.slot();
        const int code = hotbarSlot == 0 ? GLFW_KEY_GRAVE_ACCENT : GLFW_KEY_1 + hotbarSlot - 1;
        key(window, code, 0, GLFW_PRESS, 0);
        key(window, code, 0, GLFW_RELEASE, 0);
        if (!app.actionSelection.open() || app.weapons.slot() != previous)
            throw std::runtime_error("Number key must preview without equipping");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        if (const auto* timing = app.weaponSwitch.timing()) {
            if (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
                throw std::runtime_error("Switch confirmation must immediately drop the scope");
            const double ready = viewer::SimulationClock::instance().seconds() + timing->total();
            if (app.weaponSwitch.update(app.weapons, app.inventory, ready))
                while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original) app.rig.camera().cycleViewMode();
        }
    };
    key(window, GLFW_KEY_1, 0, GLFW_PRESS, 0);
    scrollCallback(window, 0, 1);
    if (app.actionSelection.selected() != 2)
        throw std::runtime_error("Scrolling up must preview the next hotbar action");
    scrollCallback(window, 0, -1);
    if (app.actionSelection.selected() != 1 || app.weapons.slot() != originalWeapons.slot())
        throw std::runtime_error("Scrolling down must preview the previous action without equipping");
    app.actionSelection.close();
    const bool originalFlashlight = app.flashlight;
    const auto viewBeforeFlashlight = app.rig.camera().view();
    key(window, GLFW_KEY_L, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_L, 0, GLFW_REPEAT, 0);
    key(window, GLFW_KEY_L, 0, GLFW_RELEASE, 0);
    if (app.flashlight == originalFlashlight || app.rig.camera().view() != viewBeforeFlashlight)
        throw std::runtime_error("L must toggle the flashlight once without reframing the camera");
    key(window, GLFW_KEY_L, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_L, 0, GLFW_RELEASE, 0);
    if (app.flashlight != originalFlashlight)
        throw std::runtime_error("A second L press must restore the flashlight");
    if (app.groundItems) {
        const auto before = app.groundItems->count();
        const auto middle = (app.boundsMin+app.boundsMax)*.5f;
        app.rig.camera().setPosition({middle.x,app.boundsMax.y+5,middle.z});
        app.rig.camera().setOrientation(-90,0);
        key(window,GLFW_KEY_F,0,GLFW_PRESS,0);
        key(window,GLFW_KEY_F,0,GLFW_REPEAT,0);
        key(window,GLFW_KEY_F,0,GLFW_RELEASE,0);
        if (app.groundItems->count()!=before+1 || app.weapons.equip(originalWeapons.slot()))
            throw std::runtime_error("F must discard one weapon and remove its inventory ownership");
        app.weapons.equip(viewer::handlingSlot);
        key(window,GLFW_KEY_H,0,GLFW_PRESS,0);
        key(window,GLFW_KEY_H,0,GLFW_RELEASE,0);
        if (app.groundItems->count()!=before || app.weapons.slot()!=originalWeapons.slot() ||
            app.weapons.equipped().loaded!=originalWeapons.equipped().loaded || app.flashlight!=originalFlashlight)
            throw std::runtime_error("H must recover and equip the weapon and ammunition without toggling the flashlight");
        app.rig.camera() = original;
    }
    const bool wasWalking = app.rig.walking();
    app.rig.enterFreeFly();
    for (int code : {GLFW_KEY_W, GLFW_KEY_S, GLFW_KEY_A, GLFW_KEY_D, GLFW_KEY_Q, GLFW_KEY_E}) {
        const auto before = app.rig.camera().position();
        key(window, code, 0, GLFW_PRESS, 0);
        moveCamera(app, 0.1f);
        key(window, code, 0, GLFW_RELEASE, 0);
        if (glm::length(app.rig.camera().position() - before) < 1e-5f) throw std::runtime_error("Movement input self-test failed");
    }
    const auto before = app.rig.camera().view();
    app.firstMouse = true;
    cursor(window, 100, 100);
    cursor(window, 145, 80);
    float change = 0;
    for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) change += std::abs(app.rig.camera().view()[c][r] - before[c][r]);
    if (change < 1e-5f) throw std::runtime_error("Mouse input self-test failed");
    const auto originalProjection = app.rig.camera().projection(1.0f);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    if (app.rig.camera().projection(1.0f) != originalProjection)
        throw std::runtime_error("Unscoped pistol changed the view mode");
    choose(5);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    const auto tenDegreeProjection = app.rig.camera().projection(1.0f);
    const float tenDegrees = glm::degrees(2.0f * std::atan(1.0f / tenDegreeProjection[1][1]));
    if (std::abs(tenDegrees - 10.0f) > 1e-5f || app.rig.camera().viewMode() != viewer::Camera::ViewMode::zoom10)
        throw std::runtime_error("Right-click 10-degree view self-test failed");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    if (app.rig.camera().projection(1.0f) != tenDegreeProjection)
        throw std::runtime_error("Mouse release changed the view mode");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    const auto oneDegreeProjection = app.rig.camera().projection(1.0f);
    const float oneDegree = glm::degrees(2.0f * std::atan(1.0f / oneDegreeProjection[1][1]));
    if (std::abs(oneDegree - 1.0f) > 1e-5f || app.rig.camera().viewMode() != viewer::Camera::ViewMode::zoom1)
        throw std::runtime_error("Right-click 1-degree view self-test failed");
    key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    if (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original || !app.actionSelection.open())
        throw std::runtime_error("Scope clicks must work without confirming or closing the hotbar selector");
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    if (app.rig.camera().projection(1.0f) != originalProjection)
        throw std::runtime_error("Right-click did not restore the original field of view");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    choose(5);
    if (app.rig.camera().viewMode() != viewer::Camera::ViewMode::zoom10)
        throw std::runtime_error("Confirming the equipped action must preserve the scope");
    choose(2);
    for (const bool wheel : {false, true}) {
        const auto loaded = app.weapons.equipped().loaded;
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        if (wheel) scrollCallback(window, 0, 1);
        else key(window, GLFW_KEY_3, 0, GLFW_PRESS, 0);
        updateWeapons(app, viewer::SimulationClock::instance().seconds());
        if (app.actionSelection.selected() != 3 || app.weaponSwitch.pending() || app.weapons.slot() != 0 ||
            app.weapons.equipped().loaded != loaded)
            throw std::runtime_error("Opening the selector with fire held must neither fire nor switch weapons");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        if (app.weaponSwitch.pending() || !app.actionSelection.open())
            throw std::runtime_error("Releasing held fire must not confirm the selector");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        if (!app.weaponSwitch.pending() || app.actionSelection.open())
            throw std::runtime_error("A fresh click must confirm the highlighted weapon");
        app.weaponSwitch.update(app.weapons, app.inventory,
            viewer::SimulationClock::instance().seconds() + app.weaponSwitch.timing()->total());
        if (app.weapons.slot() != 1) throw std::runtime_error("Fresh-click confirmation must equip the SMG");
        choose(2);
    }
    key(window, GLFW_KEY_0, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_0, 0, GLFW_RELEASE, 0);
    if (app.actionSelection.selected() != 0 || app.weapons.slot() != 0)
        throw std::runtime_error("Number-row 0 must preview Object handling without equipping");
    choose(0);
    if (app.weapons.slot() != viewer::handlingSlot)
        throw std::runtime_error("Default slot 0 failed to equip Object handling");
    choose(0);
    if (app.weaponSwitch.pending())
        throw std::runtime_error("Confirming the current action must have no switch delay");
    choose(1);
    if (app.weapons.slot() != viewer::punchSlot || app.weapons.equipped().config.hasScope)
        throw std::runtime_error("Configured Punch shortcut selection failed");
    if (app.body && app.melee) {
        const auto freshFists = app.weapons;
        const auto aim = app.rig.camera().direction();
        app.body->follow(app.rig.camera().position(), aim, true);
        app.firstMouse = true;
        cursor(window, 100, 100);
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
        cursor(window, 120, 100);
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
        if (updateWeapons(app, 0) || !app.body->punching(viewer::PlayerBodyPart::leftFist) ||
            app.body->pose().styles[0] != viewer::PunchStyle::leftHook ||
            glm::distance(aim, app.rig.camera().direction()) > .00001f)
            throw std::runtime_error("A quick rightward drag must throw a left hook without moving the camera");
        app.weapons = freshFists;
        app.body->follow(app.rig.camera().position(), aim, false);
        app.body->follow(app.rig.camera().position(), aim, true);
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        if (updateWeapons(app, 0) || !app.body->punching(viewer::PlayerBodyPart::rightFist))
            throw std::runtime_error("Fists input must strike without a muzzle flash");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        if (!app.body->punch(app.rig.camera().direction()))
            throw std::runtime_error("Fists rejection fixture must occupy the other hand");
        const auto readyAt = app.weapons.equipped().readyAt;
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        updateWeapons(app, 1);
        if (app.weapons.equipped().readyAt != readyAt)
            throw std::runtime_error("A rejected physical punch consumed the weapon cooldown");
        app.body->follow(app.rig.camera().position(), app.rig.camera().direction(), false);
        app.body->follow(app.rig.camera().position(), app.rig.camera().direction(), true);
        updateWeapons(app, 1);
        if (app.body->punching(viewer::PlayerBodyPart::rightFist))
            throw std::runtime_error("Holding a rejected punch retried without a fresh click");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
        if (updateWeapons(app, 1) || !app.body->punching(viewer::PlayerBodyPart::rightFist) ||
            app.weapons.equipped().readyAt != 1.5)
            throw std::runtime_error("A fresh click after rejection must punch without another cooldown delay");
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        app.body->follow(app.rig.camera().position(), app.rig.camera().direction(), false);
    }
    // The starter bar has Kick on 7. Bind the Molotov for this weapon-only sweep.
    if (!app.inventory.assignShortcut(7, app.weapons.state(5).itemId)) throw std::runtime_error("Cannot bind the test Molotov");
    for (int slot = 0; slot < static_cast<int>(viewer::weaponIds.size()); ++slot) {
        choose(slot + 2);
        if (app.weapons.slot() != static_cast<std::size_t>(slot))
            throw std::runtime_error("Weapon selection callback failed");
    }
    if (!app.inventory.assignShortcut(7, originalInventory.hotbar()[7])) throw std::runtime_error("Cannot restore shortcut 7");
    choose(3);
    const auto loaded = app.weapons.equipped().loaded;
    mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    updateWeapons(app, 0);
    mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    if (app.weapons.equipped().loaded != loaded - app.weapons.equipped().config.ammoPerShot)
        throw std::runtime_error("Shooting callback did not consume ammo");
    key(window, GLFW_KEY_R, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_R, 0, GLFW_RELEASE, 0);
    if (!app.weaponReload.pending() || app.weapons.equipped().loaded != loaded - 1)
        throw std::runtime_error("Reload callback must start a timer before transferring ammo");
    app.weaponReload.update(app.weapons, app.inventory,
        viewer::SimulationClock::instance().seconds() + app.weaponReload.duration());
    if (app.weapons.equipped().loaded != loaded)
        throw std::runtime_error("Reload callback did not refill magazine");
    for (const bool blocked : {true, false}) {
        viewer::Model fixture;
        fixture.boundsMin = {-5, 0, 0}; fixture.boundsMax = {5, 3, 12};
        if (blocked) {
            viewer::Primitive wall;
            for (const auto p : {glm::vec3(-5, 0, 5), {5, 0, 5}, {5, 3, 5}, {-5, 3, 5}}) {
                viewer::Vertex vertex; vertex.position = p; wall.vertices.push_back(vertex);
            }
            wall.indices = {0, 1, 2, 0, 2, 3};
            fixture.primitives.push_back(std::move(wall)); fixture.draws.push_back({});
        }
        viewer::Primitive ground;
        for (const auto p : {glm::vec3(-5, 0, -1), {-5, 0, 12}, {5, 0, 12}, {5, 0, -1}}) {
            viewer::Vertex vertex; vertex.position = p; ground.vertices.push_back(vertex);
        }
        ground.indices = {0, 1, 2, 0, 2, 3};
        fixture.draws.push_back({fixture.primitives.size(), glm::mat4(1), "terrain"});
        fixture.primitives.push_back(std::move(ground));
        const viewer::CollisionWorld world(fixture);
        viewer::ZombieLayer zombies;
        zombies.assets.emplace_back(); zombies.instances.emplace_back();
        auto& zombie = zombies.instances.front();
        zombie.transform[3] = {0, 0, 10, 1};
        zombie.restTransform = zombie.restRoot = zombie.transform;
        zombies.behaviors.create(0, viewer::SimulationClock::instance().seconds(), glm::vec3(zombie.restRoot[3]));
        AppState shot(world, fixture); shot.zombies = &zombies;
        // This fixture isolates occlusion and damage using exact crouched aim.
        if (!shot.rig.enterWalking(glm::vec3(0, 1.7f, 0)))
            throw std::runtime_error("Shooting self-test could not place a crouched player");
        shot.rig.update(.5f, 0, 0, 0, false, false, true);
        shot.rig.camera().setPosition({0, .9f, 0}); shot.rig.camera().setOrientation(90, 0);
        shot.weapons.equip(0); shot.weapons.trigger(true);
        const auto rounds = shot.weapons.equipped().loaded;
        updateWeapons(shot, 0);
        const auto* injury = zombies.damage().injury(0);
        if (zombie.ragdoll || (blocked ? injury != nullptr : !injury || injury->health != .9f) ||
            shot.weapons.equipped().loaded != rounds - 1)
            throw std::runtime_error("Single-player shooting occlusion/ammo self-test failed");
        if (zombies.behaviors.find(0)->state != viewer::ZombieState::looking || zombie.heardNoiseRevision != 1)
            throw std::runtime_error("A standalone shot must emit AI noise without audio, including behind cover");
        zombies.behaviors.find(0)->state = viewer::ZombieState::idle;
        const auto hearingCandidates = zombies.behaviorStats().hearingCandidates;
        shot.weapons.trigger(false); shot.weapons.trigger(true);
        if (updateWeapons(shot, 0) || zombie.heardNoiseRevision != 1 ||
            zombies.behaviorStats().hearingCandidates != hearingCandidates)
            throw std::runtime_error("A rejected firearm shot must not emit AI noise");
        shot.weapons.equip(2);
        shot.rig.camera().setOrientation(-90, 0); // Miss the listener and the wall.
        shot.weapons.trigger(true);
        if (!updateWeapons(shot, 0) || zombie.heardNoiseRevision != 2 ||
            zombies.behaviorStats().hearingCandidates != hearingCandidates + 1)
            throw std::runtime_error("A missed shotgun volley must emit exactly one AI noise event");
        auto grenadePhysics = std::make_shared<viewer::PhysicsWorld>();
        viewer::Grenades thrown(grenadePhysics);
        shot.grenades = &thrown;
        shot.weapons.equip(4);
        const auto grenadeId = shot.weapons.equipped().itemId;
        shot.weapons.trigger(true);
        if (updateWeapons(shot, 0) || thrown.poses().size() != 1 || shot.inventory.owns(grenadeId) ||
            shot.weapons.equipped().itemId == grenadeId || !shot.weaponReload.pending() ||
            zombies.behaviorStats().hearingCandidates != hearingCandidates + 1)
            throw std::runtime_error("Grenade click must spawn a body and consume one grenade without a muzzle flash");
        updateWeapons(shot, 10);
        if (thrown.poses().size() != 1) throw std::runtime_error("Holding left click repeated a grenade throw");
        shot.inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_INVENTORY).parent_path());
        shot.weapons = viewer::Weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY, true);
        shot.weaponReload = {};
        shot.weapons.equip(4);
        glfwSetWindowUserPointer(window, &shot);
        key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
        updateWeapons(shot, viewer::SimulationClock::instance().seconds());
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
        glfwSetWindowUserPointer(window, &app);
        if (updateWeapons(shot, viewer::SimulationClock::instance().seconds()) || thrown.poses().size() != 2 ||
            shot.weapons.grenadeThrowPower() != 0 || !shot.actionSelection.open() || shot.weapons.slot() != 4)
            throw std::runtime_error("Right-click must drop a grenade while leaving the hotbar selector open");
    }
    {
        viewer::Model fixture;
        fixture.boundsMin = {-5, 0, -5}; fixture.boundsMax = {5, 3, 5};
        viewer::CollisionWorld world(fixture);
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::BoxLayer boxes(physics); boxes.add({0, 1.5f, 0}, glm::vec3(.4f));
        viewer::DoorLayer doors({}, physics);
        AppState handling(world, fixture); handling.boxes = &boxes; handling.doors = &doors;
        handling.weapons.equip(viewer::handlingSlot);
        handling.rig.camera().setPosition({0, 1.5f, 1}); handling.rig.camera().setOrientation(-90, 0);
        if (!handling.interaction.grip(handling.rig.camera(), boxes, boxes.prop(0)))
            throw std::runtime_error("Could not grip the rotation input fixture");
        glfwSetWindowUserPointer(window, &handling);
        if (!handling.freehandCursor() || handling.showHandIcon())
            throw std::runtime_error("Grabbing must hide the hand icon while preserving freehand input");
        const auto beforeFreehand = handling.rig.camera();
        cursor(window, 100, 100); cursor(window, 160, 125);
        if (std::abs(handling.rig.camera().yawDegrees()-beforeFreehand.yawDegrees()-3.f) > .001f ||
            std::abs(handling.rig.camera().pitchDegrees()-beforeFreehand.pitchDegrees()+1.25f) > .001f ||
            glm::distance(handling.cursorFraction,glm::vec2(160.f/originalWidth,125.f/originalHeight)) > .001f)
            throw std::runtime_error("A held prop must retain normal pointer motion and half-speed look on both axes");
        handling.rig.camera() = beforeFreehand; handling.firstMouse = true;
        const auto view = handling.rig.camera().view();
        scrollCallback(window,0,1);
        scrollCallback(window,0,-1);
        if (!handling.interaction.grabbing() || handling.actionSelection.open())
            throw std::runtime_error("Scrolling a held object must adjust its distance and retain its grip and equipment");
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
        cursor(window, 100, 100); cursor(window, 160, 125);
        if (!handling.interaction.rotating() || handling.interaction.charging() || handling.rig.camera().view() != view)
            throw std::runtime_error("Right-drag must rotate the prop while keeping the camera still");
        key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
        mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
        if (handling.interaction.rotating() || !handling.interaction.grabbing())
            throw std::runtime_error("Right release with the equipment cursor must preserve the grip");
        key(window, GLFW_KEY_F, 0, GLFW_PRESS, 0);
        if (!handling.interaction.charging()) throw std::runtime_error("F must charge with the equipment cursor active");
        key(window, GLFW_KEY_F, 0, GLFW_RELEASE, 0);
        if (!handling.showHandIcon()) throw std::runtime_error("Throwing must restore the freehand icon");
        if (handling.interaction.charging() || handling.interaction.grabbing())
            throw std::runtime_error("A quick F tap must release the physical grip");
        handling.weapons.equip(0);
        if (!handling.interaction.grip(handling.rig.camera(), boxes, boxes.prop(0)))
            throw std::runtime_error("Could not grip the Crafting input fixture");
        key(window, GLFW_KEY_W, 0, GLFW_PRESS, 0);
        key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
        if (!handling.interaction.grabbing() || !handling.temporaryHandling())
            throw std::runtime_error("Opening Crafting must preserve the physical grip and enable handling");
        const auto movementStart = handling.rig.camera().position();
        moveCamera(handling,.1f);
        key(window, GLFW_KEY_W, 0, GLFW_RELEASE, 0);
        if (glm::distance(handling.rig.camera().position(),movementStart)<.01f)
            throw std::runtime_error("Opening Crafting with its free cursor must preserve held movement inputs");
        handling.rig.camera().setPosition(movementStart);
        const auto eyeBeforeCursor = handling.rig.camera();
        handling.cursorFraction = {.7f,.4f};
        const auto cursorCamera = handling.handlingCamera();
        if (cursorCamera.position() != eyeBeforeCursor.position() ||
            glm::dot(cursorCamera.direction(),eyeBeforeCursor.direction()) > .999f ||
            handling.rig.camera().view() != eyeBeforeCursor.view())
            throw std::runtime_error("Crafting cursor aim must change the interaction ray without moving the viewing camera");
        key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
        mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
        if (!handling.interaction.grabbing())
            throw std::runtime_error("Crafting left release must preserve the physical item");
        const auto parked = boxes.pose(0).center;
        key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
        physics->step(.2f);
        if (handling.interaction.grabbing() || handling.temporaryHandling() || handling.capture ||
            glm::distance(boxes.pose(0).center,parked) > .001f)
            throw std::runtime_error("Closing Crafting must leave its item parked and restore the previous free cursor");
        key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
        if (handling.interaction.grabbing() || handling.temporaryHandling())
            throw std::runtime_error("Opening the full inventory must still end physical handling");
        glfwSetWindowUserPointer(window, &app);
    }
    app.weapons.equip(viewer::handlingSlot);
    key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
    if (app.capture || !app.equipmentCursor || app.weapons.slot() != viewer::handlingSlot)
        throw std::runtime_error("Tab must unlock the cursor and preserve object handling");
    key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
    if (!app.capture || app.equipmentCursor) throw std::runtime_error("Tab must recapture the cursor");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    if (app.interaction.charging()) throw std::runtime_error("Object handling right click must not charge a throw");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    if (app.rig.camera().projection(1.0f) != originalProjection)
        throw std::runtime_error("Object handling right click changed zoom");
    if (app.doors && app.boxes) {
        key(window, GLFW_KEY_F, 0, GLFW_PRESS, 0);
        key(window, GLFW_KEY_F, 0, GLFW_REPEAT, 0);
        if (!app.interaction.charging()) throw std::runtime_error("Object handling F must charge a throw or push");
        key(window, GLFW_KEY_F, 0, GLFW_RELEASE, 0);
        if (app.interaction.charging()) throw std::runtime_error("Releasing F must end the throw charge");
    }
    app.weapons.equip(0);
    const auto cameraBeforeAlt = app.rig.camera();
    for (int code : {GLFW_KEY_LEFT_ALT, GLFW_KEY_RIGHT_ALT}) {
        const auto equippedBeforeAlt = app.weapons.slot();
        const auto loadedBeforeAlt = app.weapons.equipped().loaded;
        key(window, code, 0, GLFW_PRESS, 0);
        if (!app.temporaryHandling() || app.weapons.slot() != equippedBeforeAlt)
            throw std::runtime_error("Held Alt must enable handling without changing the equipped weapon");
        key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
        if (app.capture || !app.temporaryHandling()) throw std::runtime_error("Tab must preserve held-Alt handling with a free cursor");
        key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
        app.weapons.trigger(true); updateWeapons(app, 20);
        if (app.weapons.equipped().loaded != loadedBeforeAlt)
            throw std::runtime_error("Temporary handling fired the held weapon");
        key(window, code, 0, GLFW_REPEAT, 0);
        key(window, code, 0, GLFW_RELEASE, 0);
        if (app.temporaryHandling()) throw std::runtime_error("Alt release must restore weapon controls");
        if (!app.capture || app.driver.thirdPerson() || app.rig.camera().position() != cameraBeforeAlt.position() ||
            app.rig.camera().view() != cameraBeforeAlt.view())
            throw std::runtime_error("Alt must leave mouse capture and the on-foot camera unchanged");
    }
    const auto slotBeforeCrafting = app.weapons.slot();
    const auto loadedBeforeCrafting = app.weapons.equipped().loaded;
    key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F5, 0, GLFW_REPEAT, 0);
    if (app.hudScreen != viewer::HudScreen::Crafting || app.capture || !app.equipmentCursor ||
        !app.temporaryHandling() || app.weapons.slot() != slotBeforeCrafting)
        throw std::runtime_error("F5 must open Crafting with a free cursor and temporary handling without changing equipment");
    key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
    if (!app.capture || app.hudScreen != viewer::HudScreen::Crafting || !app.temporaryHandling())
        throw std::runtime_error("Tab must resume looking while keeping the Crafting frame and handling active");
    app.weapons.trigger(true); updateWeapons(app, 21);
    if (app.weapons.equipped().loaded != loadedBeforeCrafting)
        throw std::runtime_error("Crafting must suppress firing even after recapturing the mouse");
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay || !app.capture || app.temporaryHandling())
        throw std::runtime_error("Escape must close Crafting and restore the previous capture state");
    key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Crafting || app.capture || !app.temporaryHandling())
        throw std::runtime_error("Entering Crafting from the full inventory must enable handling and free its cursor");
    key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Inventory || !app.capture || app.temporaryHandling())
        throw std::runtime_error("Leaving Crafting for a full page must restore capture and end its handling override");
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_HOME, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_HOME, 0, GLFW_RELEASE, 0);
    if (!app.capture) throw std::runtime_error("Home must not change capture");
    key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_TAB, 0, GLFW_RELEASE, 0);
    focusCallback(window, GLFW_FALSE);
    focusCallback(window, GLFW_TRUE);
    if (app.capture || !app.equipmentCursor) throw std::runtime_error("Focus loss changed the Tab cursor");
    key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F5, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay || app.capture || !app.equipmentCursor || app.temporaryHandling())
        throw std::runtime_error("Closing Crafting must preserve an originally released cursor");
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    if (app.rig.camera().projection(1.0f) != originalProjection)
        throw std::runtime_error("Released cursor changed zoom");
    key(window, GLFW_KEY_TAB, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_TAB, 0, GLFW_RELEASE, 0);
    focusCallback(window, GLFW_FALSE);
    focusCallback(window, GLFW_TRUE);
    if (!app.capture || !app.firstMouse) throw std::runtime_error("Refocusing must resume mouse look");
    key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F12, 0, GLFW_REPEAT, 0);
    if (app.hudScreen != viewer::HudScreen::Settings || !app.capture)
        throw std::runtime_error("F12 must open Settings without changing the capture preference");
    const bool cached = app.distantSceneCache;
    key(window, GLFW_KEY_F7, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F7, 0, GLFW_RELEASE, 0);
    if (app.distantSceneCache != cached) throw std::runtime_error("F7 changed scenery while editing Settings");
    key(window, GLFW_KEY_F12, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay || !app.capture)
        throw std::runtime_error("F12 must close Settings and retain mouse capture");
    key(window, GLFW_KEY_F7, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F7, 0, GLFW_REPEAT, 0);
    key(window, GLFW_KEY_F7, 0, GLFW_RELEASE, 0);
    if (app.distantSceneCache == cached) throw std::runtime_error("F7 must toggle scenery once per press");
    app.distantSceneCache = cached; // Keep the self-test out of the user's saved preferences.
    resize(window, 800, 600);
    if (app.width != 800 || app.height != 600) throw std::runtime_error("Resize callback self-test failed");
    glfwSetWindowSize(window, originalWidth, originalHeight);
    glfwPollEvents();
    glfwGetFramebufferSize(window, &app.width, &app.height);
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    if (glfwWindowShouldClose(window) || app.hudScreen != viewer::HudScreen::MissionMenu)
        throw std::runtime_error("Escape must open the mission menu without leaving");
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay) throw std::runtime_error("Escape must resume from the mission menu");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    app.keys.fill(false);
    app.rig.camera() = original;
    app.weapons = originalWeapons;
    app.inventory = originalInventory;
    if (wasWalking && !app.rig.enterWalking()) throw std::runtime_error("Failed to restore walking mode after input test");
    app.firstMouse = true;
    std::cout << "Input self-test passed: movement, mouse capture, object-handling skill, F5 Crafting, flashlight toggle, weapon selection/fire/reload/discard/pickup, shot occlusion, scope, resize, Escape\n";
}

void fpsInputSelfTest(GLFWwindow* window) {
    auto& app = state(window);
    const auto key = glfwSetKeyCallback(window, keyCallback);
    const bool wasWalking = app.rig.walking();
    key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Inventory || app.rig.walking() != wasWalking)
        throw std::runtime_error("F1 failed to open inventory without changing camera mode");
    key(window, GLFW_KEY_F1, 0, GLFW_REPEAT, 0);
    if (app.hudScreen != viewer::HudScreen::Inventory) throw std::runtime_error("Repeated F1 closed inventory");
    key(window, GLFW_KEY_2, 0, GLFW_PRESS, 0);
    if (app.keys[GLFW_KEY_2]) throw std::runtime_error("Inventory passed gameplay input through");
    key(window, GLFW_KEY_F2, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Skills) throw std::runtime_error("F2 failed to select skills");
    const bool collisionBeforeScreens = app.collisionDebug;
    key(window, GLFW_KEY_F3, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Health || app.collisionDebug != collisionBeforeScreens)
        throw std::runtime_error("F3 failed to open health without toggling collision debugging");
    key(window, GLFW_KEY_F4, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F4, 0, GLFW_REPEAT, 0);
    if (app.hudScreen != viewer::HudScreen::Map) throw std::runtime_error("F4 failed to select map without repeat toggling");
    key(window, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay || glfwWindowShouldClose(window))
        throw std::runtime_error("Escape did not close the map screen before quitting");
    key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_F1, 0, GLFW_PRESS, 0);
    if (app.hudScreen != viewer::HudScreen::Gameplay) throw std::runtime_error("Active screen key did not close inventory");
    key(window, GLFW_KEY_F8, 0, GLFW_PRESS, 0);
    if (app.rig.walking()) throw std::runtime_error("F8 failed to select free-fly mode");
    key(window, GLFW_KEY_F9, 0, GLFW_PRESS, 0);
    if (!app.rig.walking()) throw std::runtime_error("F9 failed to select FPS mode");
    for (int frame = 0; frame < 120; ++frame) moveCamera(app, 1.0f / 120.0f);
    if (!app.rig.player().grounded()) throw std::runtime_error("FPS player did not settle on the ground");
    const float feet = app.rig.player().feet().y;
    const float eyeHeight = app.rig.camera().position().y - feet;
    if (std::abs(eyeHeight - 1.7f) > 0.003f) throw std::runtime_error("FPS camera is not at human eye height");
    key(window, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
    moveCamera(app, 1.0f / 60.0f);
    key(window, GLFW_KEY_SPACE, 0, GLFW_RELEASE, 0);
    if (app.rig.player().verticalVelocity() <= 0) throw std::runtime_error("Space failed to start a grounded jump");
    for (int frame = 0; frame < 240; ++frame) moveCamera(app, 1.0f / 120.0f);
    if (!app.rig.player().grounded() || std::abs(app.rig.player().feet().y - feet) > 0.03f)
        throw std::runtime_error("FPS jump failed to return to the supporting ground");
    key(window, GLFW_KEY_LEFT_CONTROL, 0, GLFW_PRESS, 0);
    moveCamera(app, 1.0f / 120.0f);
    if (app.rig.player().stance() != viewer::PlayerStance::Crouched)
        throw std::runtime_error("Held Ctrl failed to crouch");
    if (app.rig.player().eyeHeight() <= 1.f || app.rig.player().eyeHeight() >= 1.7f)
        throw std::runtime_error("Crouching must begin gradually");
    for (int frame = 0; frame < 40; ++frame) moveCamera(app, 1.f / 120.f);
    if (std::abs(app.rig.player().eyeHeight() - 1.f) > .001f)
        throw std::runtime_error("Crouching failed to reach its final height");
    key(window, GLFW_KEY_LEFT_CONTROL, 0, GLFW_RELEASE, 0);
    moveCamera(app, 1.0f / 120.0f);
    if (app.rig.player().eyeHeight() <= 1.f || app.rig.player().eyeHeight() >= 1.7f)
        throw std::runtime_error("Standing from crouch must begin gradually");
    for (int frame = 0; frame < 40; ++frame) moveCamera(app, 1.f / 120.f);
    if (app.rig.player().stance() != viewer::PlayerStance::Standing)
        throw std::runtime_error("Releasing Ctrl failed to stand");
    key(window, GLFW_KEY_C, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_C, 0, GLFW_REPEAT, 0);
    key(window, GLFW_KEY_C, 0, GLFW_RELEASE, 0);
    moveCamera(app, 1.0f / 120.0f);
    moveCamera(app, 1.0f / 120.0f);
    if (app.rig.player().stance() != viewer::PlayerStance::Prone)
        throw std::runtime_error("A short prone press must toggle once, ignore repeats and persist after release");
    if (app.rig.player().eyeHeight() <= .35f || app.rig.player().eyeHeight() >= 1.7f)
        throw std::runtime_error("Going prone must begin gradually");
    for (int frame = 0; frame < 100; ++frame) moveCamera(app, 1.f / 120.f);
    if (std::abs(app.rig.player().eyeHeight() - .35f) > .001f || !app.rig.player().collisionBox())
        throw std::runtime_error("Going prone failed to reach its final box and camera height");
    key(window, GLFW_KEY_C, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_C, 0, GLFW_RELEASE, 0);
    moveCamera(app, 1.0f / 120.0f);
    if (app.rig.player().eyeHeight() <= .35f || app.rig.player().eyeHeight() >= 1.7f)
        throw std::runtime_error("Getting up from prone must begin gradually");
    for (int frame = 0; frame < 100; ++frame) moveCamera(app, 1.f / 120.f);
    if (app.rig.player().stance() != viewer::PlayerStance::Standing)
        throw std::runtime_error("A second prone press failed to stand");
    const bool overlay = app.collisionDebug;
    key(window, GLFW_KEY_F10, 0, GLFW_PRESS, 0);
    if (app.collisionDebug == overlay) throw std::runtime_error("F10 failed to toggle collision debugging");
    key(window, GLFW_KEY_F10, 0, GLFW_PRESS, 0);
    const auto walkingEye = app.rig.camera().position();
    key(window, GLFW_KEY_F8, 0, GLFW_PRESS, 0);
    if (glm::length(app.rig.camera().position() - walkingEye) > 1e-5f)
        throw std::runtime_error("Leaving FPS mode moved the free-fly camera unexpectedly");
    key(window, GLFW_KEY_F9, 0, GLFW_PRESS, 0);
    app.keys.fill(false);
    std::cout << "FPS input self-test passed: F8/F9 modes, 1.70 m eye height, Space jump/landing, Ctrl crouch, prone toggle, F10 overlay\n";
}

std::vector<viewer::DebugVertex> collisionOverlay(const AppState& app) {
    std::vector<viewer::DebugVertex> vertices;
    const auto near = app.rig.hasPlayer() ? app.rig.player().feet() : app.rig.camera().position();
    for (const auto& point : app.world.debugLines(near, 12.0f))
        vertices.push_back({point, {0.95f, 0.65f, 0.10f}});
    if (!app.rig.hasPlayer()) return vertices;
    const auto& player = app.rig.player();
    const auto& config = player.config();
    const auto color = player.grounded() ? glm::vec3(0.15f, 1.0f, 0.3f) : glm::vec3(1.0f, 0.2f, 0.25f);
    const auto line = [&](glm::vec3 a, glm::vec3 b, glm::vec3 tint) {
        vertices.push_back({a, tint}); vertices.push_back({b, tint});
    };
    const auto feet = player.feet();
    constexpr int slices = 24;
    constexpr float pi = 3.14159265359f;
    if (const auto box = player.collisionBox()) {
        const auto corners = viewer::collisionBoxCorners(*box);
        for (unsigned i = 0; i < corners.size(); ++i) for (unsigned bit : {1u, 2u, 4u})
            if (!(i & bit)) line(corners[i], corners[i | bit], color);
    } else for (int i = 0; i < slices; ++i) {
        const float a = 2.0f * pi * static_cast<float>(i) / slices;
        const float b = 2.0f * pi * static_cast<float>(i + 1) / slices;
        for (float y : {config.radius, player.bodyHeight() - config.radius}) {
            line(feet + glm::vec3(config.radius * std::cos(a), y, config.radius * std::sin(a)),
                 feet + glm::vec3(config.radius * std::cos(b), y, config.radius * std::sin(b)), color);
        }
        // Two perpendicular great circles show the rounded capsule caps.
        for (int axis = 0; axis < 2; ++axis) {
            const auto capPoint = [&](float angle) {
                const float y = std::sin(angle);
                glm::vec3 p(0, y * config.radius + (y > 0 ? player.bodyHeight() - config.radius : config.radius), 0);
                p[axis == 0 ? 0 : 2] = std::cos(angle) * config.radius;
                return feet + p;
            };
            line(capPoint(a), capPoint(b), color);
        }
    }
    line(feet, feet + player.groundNormal(), {0.2f, 0.9f, 1.0f});
    for (glm::vec3 axis : {glm::vec3(0.12f, 0, 0), glm::vec3(0, 0, 0.12f)})
        line(feet - axis, feet + axis, {1.0f, 1.0f, 1.0f});
    return vertices;
}

void APIENTRY debugMessage(GLenum, GLenum type, GLuint id, GLenum severity,
                          GLsizei, const GLchar* message, const void*) {
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    std::cerr << "OpenGL debug [" << id << ", type 0x" << std::hex << type
              << ", severity 0x" << severity << std::dec << "]: " << message << '\n';
}

void initializeGraphics(bool allowSoftware) {
    const auto text = [](GLenum name) {
        const auto* value = glGetString(name);
        return value ? std::string(reinterpret_cast<const char*>(value)) : std::string("unavailable");
    };
    const auto renderer = text(GL_RENDERER);
    std::cout << "OpenGL: " << text(GL_VERSION) << "\nRenderer: " << renderer
              << "\nVendor: " << text(GL_VENDOR) << "\nGLSL: " << text(GL_SHADING_LANGUAGE_VERSION) << '\n';
    GLint major = 0, minor = 0, profile = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    if ((major < 3 || (major == 3 && minor < 3)) || !(profile & GL_CONTEXT_CORE_PROFILE_BIT))
        throw std::runtime_error("OpenGL 3.3 or newer Core Profile is required");
    std::string lower = renderer;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool software = lower.find("llvmpipe") != std::string::npos || lower.find("softpipe") != std::string::npos ||
                          lower.find("software") != std::string::npos || lower.find("swrast") != std::string::npos;
    if (software && !allowSoftware)
        throw std::runtime_error("A software OpenGL driver was selected. Enable GPU access/install its driver; --allow-software permits diagnostic rendering only.");
    if (software) std::cerr << "Diagnostic software rendering: GPU acceleration is NOT active.\n";
#ifndef NDEBUG
    if (major > 4 || (major == 4 && minor >= 3) || glfwExtensionSupported("GL_KHR_debug")) {
        const auto callback = reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKPROC>(glfwGetProcAddress("glDebugMessageCallback"));
        if (callback) {
            glEnable(GL_DEBUG_OUTPUT);
            glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            callback(debugMessage, nullptr);
            std::cout << "OpenGL debug callback enabled\n";
        }
    } else std::cout << "KHR_debug unavailable; using glGetError checks\n";
#endif
    viewer::Renderer::checkErrors("context initialization");
}

int run(const Options& options) {
    if (options.vulkan) {
#ifndef GD_VULKAN
        throw std::runtime_error("Vulkan viewer unavailable in this build. Configure with -DGD_VULKAN=ON and rebuild godollo_viewer.");
#else
        if (options.selfTest || options.selfTestFPS || options.gpuTrees || options.explicitZombies ||
            options.zombieView || options.explicitZombieCount || options.dogCount || options.explicitBirds ||
            !options.scenario.empty() || !options.frameProfile.empty() || options.benchmarkWalkYaw ||
            options.hudScreen != viewer::HudScreen::Gameplay || options.night || options.explicitDayNight ||
            options.weather.rain || options.explicitWeather || options.weather.treeWind ||
            options.weather.clouds || options.weather.fogPatches || options.weather.windDebris || options.crops)
            throw std::runtime_error("Experimental Vulkan supports daytime scenery and camera movement. Use --renderer opengl for gameplay, weather and OpenGL trials.");
#endif
    }
    std::cout << "Loading: " << options.model << '\n';
    viewer::MapSource mapSource(options.model);
    auto model = viewer::loadSceneMap(mapSource);
    std::filesystem::path streetlightPoles;
    if (!options.noPoles) {
        const bool explicitPoles = !options.poles.empty();
        const auto path = explicitPoles ? options.poles : options.model.parent_path() / "poles.instances.json";
        if (explicitPoles || std::filesystem::exists(path)) {
            try {
                auto poles = viewer::loadPoleLayer(path, mapSource);
                std::cout << "Poles: " << poles.columns.size() << " columns in "
                          << poles.batches.draws.size() << " spatial batches\n";
                viewer::appendPoleLayer(model, std::move(poles));
                if (options.streetlights) streetlightPoles = path;
            } catch (const std::exception& error) {
                if (explicitPoles) throw;
                std::cerr << "Adjacent pole layer skipped: " << error.what()
                          << "\nRun tools/prepare_pole_instances.py for this map.\n";
            }
        }
    }
    if (!options.noGuardrails) {
        const bool explicitGuardrails = !options.guardrails.empty();
        const auto path = explicitGuardrails ? options.guardrails : options.model.parent_path() / "guardrails.glb";
        if (explicitGuardrails || std::filesystem::exists(path)) {
            try {
                auto layer = viewer::loadGuardrailLayer(path, mapSource);
                std::cout << "Guardrails: " << layer.ways << " mapped ways, " << layer.lengthMeters
                          << " m in " << layer.model.draws.size() << " spatial batches\n";
                viewer::appendStaticModel(model, std::move(layer.model));
            } catch (const std::exception& error) {
                if (explicitGuardrails) throw;
                std::cerr << "Adjacent guardrail layer skipped: " << error.what()
                          << "\nRun tools/prepare_guardrails.py for this map.\n";
            }
        }
    }
    std::optional<viewer::TreeLayer> trees;
    const auto vegetation = viewer::vegetationPaths(options.vegetation, options.model,
        VIEWER_FOREST_CONFIG, options.trees);
    if (!options.noTrees && !vegetation.trees.empty()) {
        const bool explicitTrees = vegetation.requireTrees;
        const auto& path = vegetation.trees;
        if (explicitTrees || std::filesystem::exists(path)) {
            try {
                std::cout << "Loading trees: " << path << '\n';
                trees = viewer::loadTreeLayer(path, mapSource, !options.vulkan);
                std::cout << "Trees: " << trees->instances.size() << " instances, " << trees->assets.size()
                          << " shared assets; frustum culling " << (options.treeCulling ? "on" : "off") << '\n';
                for (const auto& asset : trees->assets)
                    for (const auto& warning : asset.model.warnings)
                        std::cerr << "Tree asset " << asset.id << ": " << warning << '\n';
            } catch (const std::exception& error) {
                if (explicitTrees) throw;
                std::cerr << "Adjacent tree layer skipped: " << error.what()
                          << "\nRegenerate placements for this map, or use --trees FILE to select a layer.\n";
            }
        }
    }
    const auto water = options.model.parent_path() / "water.glb";
    if (std::filesystem::exists(water)) {
        try {
            viewer::applyWaterLayer(model, water, mapSource, trees ? &*trees : nullptr);
        } catch (const std::exception& error) {
            std::cerr << "Adjacent water layer skipped: " << error.what()
                      << "\nRun tools/prepare_water.py for this map.\n";
        }
    }
    // The water companion contributes fence panels along bridge edges.
    if (options.noFences)
        std::cout << "Fences disabled: " << viewer::removeFenceDraws(model) << " draw instances removed\n";
    auto physics = std::make_shared<viewer::PhysicsWorld>(std::filesystem::path(VIEWER_WEAPON_CONFIGS).parent_path(),
                                                         viewer::PhysicsWorld::simulationWorkers());
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics, viewer::loadDoorConfig(VIEWER_DOOR_CONFIG));
    viewer::ZombieDoorCollision zombieDoorCollision(physics);
    std::cout << "Doors: " << doors.count() << " hinged panels; nearby physics activation\n";
    std::size_t triangles = 0;
    for (const auto& draw : model.draws) triangles += model.primitives.at(draw.primitive).indices.size() / 3;
    std::cout << "Loaded " << model.primitives.size() << " primitives, " << model.draws.size()
              << " draw instances, " << triangles << " triangles, " << model.images.size() << " images\n";
    for (const auto& warning : model.warnings) std::cerr << "Model warning: " << warning << '\n';
    viewer::CollisionWorld collision(model, {}, &doors);
    std::optional<viewer::ForestLayer> forests;
    if (!options.noTrees && !options.noForests && !vegetation.forests.empty()) {
        const bool explicitForests = vegetation.requireForests;
        const auto& path = vegetation.forests;
        if (explicitForests || (model.geographicFrame && std::filesystem::exists(path))) {
            try {
                if (!trees) trees.emplace();
                const auto before = trees->instances.size();
                std::cout << "Loading runtime forests: " << path << '\n';
                forests = viewer::loadForestLayer(path, mapSource, model, collision, *trees, !options.vulkan);
                std::cout << "Forests: " << forests->patches.size() << " patches, "
                          << trees->instances.size()-before << " deterministic trees/shrubs; individual vegetation within "
                          << forests->detailDistance << " m or through either scope\n";
            } catch (const std::exception& error) {
                if (explicitForests) throw;
                std::cerr << "Runtime forest layer skipped: " << error.what() << '\n';
            }
        }
    }
    // Town geometry, trunks and live props participate in walking collision.
    // Shrub cards provide vision cover separately from solid collision.
    viewer::BoxLayer boxes(physics);
    viewer::Grenades grenades(physics);
    viewer::FireEffects fireEffects;
    if (trees && options.treeCollisions) viewer::installTreeTrunks(collision, *trees);
    collision.encloseMap();
    collision.enableWindows(model);
#ifdef GD_VULKAN
    if (options.vulkan) {
        viewer::prepareBuildingAppearance(model);
        GLFWLifetime lifetime;
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        const auto title = "Gödöllő Viewer — Vulkan (experimental) — " + options.model.filename().string();
        std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
            viewer::createApplicationWindow(options.graphics.renderSize(), title.c_str(), options.graphics.windowMode, options.hidden),
            glfwDestroyWindow);
        if (!window) throw std::runtime_error("Cannot create a window for Vulkan");
        int width, height;
        glfwGetFramebufferSize(window.get(), &width, &height);
        viewer::CameraRig rig(collision, model.boundsMin, model.boundsMax, float(std::max(width,1))/std::max(height,1));
        if (options.fps) {
            auto eye = (model.boundsMin + model.boundsMax) * .5f;
            eye.y = model.boundsMax.y + 5;
            if (options.spawn) { eye.x = options.spawn->x; eye.z = options.spawn->y; }
            if (!rig.enterWalking(eye)) throw std::runtime_error("Unable to find a valid FPS starting position");
            // Start looking down the street instead of inheriting the overview's steep pitch.
            rig.camera().setOrientation(-90.f, -4.f);
        }
        viewer::vulkan::Options vk;
        vk.sceneCulling = options.sceneCulling;
        vk.treeCulling = options.treeCulling;
        vk.treeCanopyShading = options.treeCanopyShading;
        vk.shrubOutlines = options.shrubOutlines;
        vk.nearestTrees = options.treeNearestFiltering;
        vk.treeShape = options.treeCardShape;
        vk.billboardDistance = options.treeBillboardDistance;
        vk.oldForestDistance = options.oldForestDistance;
        vk.sky = options.sky;
        vk.haze = options.haze;
        vk.treeShadows = options.treeShadows;
        vk.sunReceiverCulling = options.sunReceiverCulling;
        vk.shadowSize = options.shadows ? options.graphics.sunShadowResolution : 0;
        vk.coarseTerrain = options.terrainMaterial != viewer::TerrainMaterial::Full;
        vk.allowSoftware = options.allowSoftware;
        vk.hidden = options.hidden;
        vk.fixedStep = options.fixedStep;
        vk.profile = options.profile;
        vk.frames = options.frames;
        vk.screenshot = options.screenshot;
        return viewer::vulkan::run(window.get(), rig, model, trees ? &*trees : nullptr,
                                   forests ? &*forests : nullptr, vk);
    }
#endif
    viewer::WindowSave windowSave(collision.windows(),options.windowSave,mapSource);
    if (trees) viewer::setForestShrubCover(collision, *trees);
    auto undergrowth = trees ? viewer::UndergrowthIndex(*trees) : viewer::UndergrowthIndex{};
    viewer::UndergrowthEmitter undergrowthEmitter;
    collision.setBoxes(&boxes);
    viewer::PhysicsScene physicsScene(physics, collision, model.boundsMin, model.boundsMax);
    // Match the server's furnishing seed across repeated benchmark walks.
    viewer::InteriorObjects interiors(model, doors, options.benchmarkWalkYaw ? 1u : std::random_device{}());
    viewer::FloorplanLayer floorplans(model, doors, collision);
    const auto& collisionStats = collision.stats();
    std::cout << "Collision world: " << collisionStats.triangles << " triangles, "
              << collisionStats.buildings << " buildings, " << collisionStats.bvhNodes << " BVH nodes, "
              << collisionStats.trunks << " tree trunks\n";
    // Source identities suppress procedural spawns; saved destinations may be
    // outside forests. Keep the state and generator alive through the layer.
    std::optional<viewer::DoodadState> doodadState;
    std::optional<viewer::DoodadPlacementGenerator> doodadGenerator;
    std::unique_ptr<viewer::DoodadLayer> doodads;
    std::array<viewer::Model,viewer::doodadKindCount> doodadModels;
    auto doodadSave = options.doodadSave;
    std::uint64_t savedDoodadRevision = 0;
    if (forests && !options.noDoodads) {
        if (doodadSave.empty()) {
            doodadSave = viewer::logicalMapPath(options.model);
            doodadSave.replace_extension(".doodads.json");
        }
        doodadState.emplace(mapSource.sha256()+":"+viewer::fileSha256(vegetation.forests));
        try {
            doodadState->load(doodadSave);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string(error.what()) +
                "\nDoodad identity is map SHA-256:forest configuration SHA-256. Regenerating either file can invalidate a save."
                "\nThe existing save has been left unchanged. Use --doodad-save FILE with a separate save path,"
                " or --no-doodads to launch without forest props.");
        }
        savedDoodadRevision = doodadState->revision();
        doodadGenerator.emplace(*forests,collision);
        constexpr std::array<const char*,viewer::doodadKindCount> names{"branch","stone","beer_bottle"};
        for (std::size_t i=0; i<names.size(); ++i)
            doodadModels[i] = viewer::loadModel(std::filesystem::path(VIEWER_DOODAD_ASSETS)/(std::string(names[i])+".glb"));
        doodads = std::make_unique<viewer::DoodadLayer>(physics,*doodadGenerator,*doodadState,doodadModels);
        std::cout << "Doodads: forest-only cells; " << doodadState->changes().size()
                  << " saved moves; " << doodadSave << '\n';
    }
    std::optional<viewer::ZombieScenarioConfig> scenario;
    if (!options.scenario.empty()) scenario = viewer::loadZombieScenarioConfig(options.scenario);
    if (scenario && options.noZombies && scenario->count())
        throw std::runtime_error("This scenario contains zombies; omit --no-zombies");
    viewer::DogLayer dogs;
    if (scenario && !scenario->dogPacks.empty()) dogs = viewer::loadDogScenario(options.dogs,collision,model,*scenario);
    else if (options.dogCount) {
        const auto center = options.spawn.value_or(glm::vec2((model.boundsMin.x+model.boundsMax.x)*.5f,
            (model.boundsMin.z+model.boundsMax.z)*.5f));
        dogs = viewer::loadDogLayer(options.dogs, collision, model, center, options.dogCount, 100);
    }
    dogs.setPhysicsWorld(physics);
    std::optional<viewer::ZombieLayer> zombies;
    std::unique_ptr<viewer::InteriorZombies> interiorZombies;
    const auto interiorReserve = doors.count() ? viewer::interiorZombieReserve : 0;
    std::optional<viewer::ZombieScenarioConfig::Player> scenarioPlayer;
    auto navmesh = viewer::logicalMapPath(options.model);
    navmesh.replace_extension(".navmesh");
    const auto extent = model.boundsMax - model.boundsMin;
    const bool townSizedTerrain = collisionStats.terrainTriangles != 0 && extent.x >= 100 && extent.z >= 100;
    if (scenario) {
        scenarioPlayer = scenario->player;
        if (scenario->count()) {
            const auto path = options.zombies.empty() ? std::filesystem::path(VIEWER_ZOMBIE_ASSETS) : options.zombies;
            zombies = viewer::loadZombieScenario(path, collision, model, navmesh, *scenario, interiorReserve);
            if (interiorReserve) interiorZombies = std::make_unique<viewer::InteriorZombies>(scenario->count(), interiorReserve);
            if (options.fullScenarioMovement) zombies->setDistantScenarioTravelEnabled(false);
        }
        std::cout << "Scenario: " << options.scenario << "; " << (zombies ? zombies->instances.size() : 0)
                  << " zombies; " << dogs.instances.size() << " dogs; "
                  << (scenario->needsNavigation() ? "travel routes preplanned" : "initially idle") << '\n';
    } else if (!options.noZombies && (options.explicitZombies || townSizedTerrain)) {
        const auto path = options.zombies.empty() ? std::filesystem::path(VIEWER_ZOMBIE_ASSETS) : options.zombies;
        if (options.explicitZombies || viewer::hasZombieModels(path)) {
            const auto middle = (model.boundsMin + model.boundsMax) * .5f;
            const auto center = options.spawn.value_or(glm::vec2(middle.x, middle.z));
            const auto boundary = options.explicitZombieRadius ? std::vector<glm::vec2>{} :
                viewer::zombieParkBoundary(model, VIEWER_ZOMBIE_PARK);
            const auto count = !boundary.empty() && !options.explicitZombieCount ? 300 : options.zombieCount;
            zombies = viewer::loadZombieLayer(path, collision, model, center,
                                              static_cast<std::size_t>(count), options.zombieRadius, boundary, interiorReserve);
            if (interiorReserve) interiorZombies = std::make_unique<viewer::InteriorZombies>(count, interiorReserve);
            if (!boundary.empty()) std::cout << "Zombie placement: evenly spread across Grassalkovich Royal Palace gardens\n";
            std::cout << "Zombies: " << zombies->instances.size() << " instances, " << zombies->assets.size()
                      << " shared animated assets; looping idle with individual phase offsets\n";
        } else std::cerr << "Zombie assets are missing at " << path << "; see assets/zombies/README.md for download instructions.\n";
    }
    if (zombies) {
        if (interiorZombies) std::cout << "Interior zombies: " << interiorZombies->reserveCount() << " shared dormant slots\n";
        zombies->attachPhysics(physics);
        zombies->setRagdollCleanupHeight(model.boundsMin.y - 10.f);
        zombies->setPerceptionStaggering(options.zombiePerceptionStaggering);
        zombies->setPerceptionEnabled(options.zombiePerception);
        zombies->setHouseNavigation(&floorplans);
        if (const auto* navigation = zombies->navigation()) {
            std::cout << "Scenario navigation: " << navmesh
                      << "; g+8h, 50000 nodes, " << navigation->pathArenaBytes() << " path bytes"
                      << "; cache SHA256 " << navigation->meshSha256()
                      << "; embedded replay SHA256 " << navigation->sourceSha256() << '\n';
        }
    }
    std::unique_ptr<viewer::ZombiePlayerCollision> zombieCollisions;
    if (zombies) {
        zombieCollisions = std::make_unique<viewer::ZombiePlayerCollision>(*zombies);
        collision.setCharacterContacts(zombieCollisions->source());
    }
    if (!dogs.instances.empty())
        viewer::configureDogHunting(dogs,mapSource,floorplans.footprints(),
            zombies && zombies->navigation() ? zombies->navigation()->sharedMesh() : nullptr);
    GLFWLifetime lifetime;
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
#ifndef NDEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
    const auto title = "Gödöllő Viewer — " + options.model.filename().string();
    const auto initialSize = options.graphics.renderSize();
    std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
        viewer::createOpenGLWindow(initialSize, title.c_str(), options.graphics.windowMode, options.hidden,
                                   options.openGLOverride.value_or(options.graphics.openGLVersion)), glfwDestroyWindow);
    glfwSwapInterval(options.frames > 0 ? 0 : 1);
    initializeGraphics(options.allowSoftware);
    AppState app(collision, model);
    app.boundsMin = model.boundsMin;
    app.boundsMax = model.boundsMax;
    app.hidden = options.hidden;
    app.collisionDebug = options.collisionDebug;
    glfwGetFramebufferSize(window.get(), &app.width, &app.height);
    const auto renderAspect = float(initialSize.x) / initialSize.y;
    app.rig.frame(renderAspect);
    std::cout << viewer::windowModeNames.at(static_cast<int>(options.graphics.windowMode)) << "; render resolution "
              << initialSize.x << 'x' << initialSize.y
              << "; GUI resolution " << app.width << 'x' << app.height << '\n';
    if (options.fps || scenarioPlayer) {
        auto preferred = (model.boundsMin + model.boundsMax) * 0.5f;
        preferred.y = model.boundsMax.y + 5.0f;
        if (scenarioPlayer) { preferred.x = scenarioPlayer->spawn[0]; preferred.z = scenarioPlayer->spawn[1]; }
        if (options.spawn) { preferred.x = options.spawn->x; preferred.z = options.spawn->y; }
        if (!app.rig.enterWalking(preferred)) throw std::runtime_error("Unable to find a valid FPS starting position");
        if (scenarioPlayer)
            app.rig.camera().setOrientation(scenarioPlayer->orientation[0], scenarioPlayer->orientation[1]);
    }
    if (options.zombieView && zombies)
        app.rig.camera().frame(zombies->boundsMin, zombies->boundsMax, renderAspect);
    viewer::VehicleLayer cars(physics, viewer::loadVehicleConfigs(VIEWER_VEHICLES));
    const auto placements = options.noCars ? std::optional<std::vector<viewer::VehiclePlacement>>{} :
        viewer::loadVehiclePlacements(mapSource);
    if (placements) {
        viewer::placeVehicles(cars, *placements, collision);
        std::cout << "Loaded " << cars.count() << " parked cars with repeatable vehicle types (seed "
                  << viewer::vehiclePlacementSeed << ")\n";
    } else if (!options.noCars) {
        const auto carOrigin = app.rig.walking() ? app.rig.camera().position() :
            glm::vec3((model.boundsMin.x + model.boundsMax.x) * .5f, model.boundsMax.y + 2, (model.boundsMin.z + model.boundsMax.z) * .5f);
        std::mt19937 random(viewer::vehiclePlacementSeed);
        const auto type = std::uniform_int_distribution<std::size_t>(0,cars.typeCount()-1)(random);
        if (viewer::placeVehicleNear(cars, collision, carOrigin, model.boundsMin, model.boundsMax,type)) {
            const auto p = cars.pose(0).chassis.center;
            std::cout << "Car at (" << p.x << ", " << p.y << ", " << p.z << "); aim at the driver door and press Enter to get in\n";
        } else std::cout << "No clear terrain footprint near spawn for the prototype car\n";
    }
    collision.setVehicles(&cars);
    if (placements && app.rig.walking() && !app.rig.enterWalking(app.rig.camera().position()))
        throw std::runtime_error("Unable to find a valid FPS starting position beside parked vehicles");
    app.cars = &cars;
    viewer::BirdFeedback birdFeedback;
    std::unique_ptr<viewer::BirdFlocks> birds;
    std::unique_ptr<viewer::BirdRenderer> birdRenderer;
    if (!options.noBirds && (options.explicitBirds || townSizedTerrain)) {
        birds = std::make_unique<viewer::BirdFlocks>(collision, trees ? &*trees : nullptr,
            model.boundsMin, model.boundsMax, app.rig.camera().position(), options.birds);
        if (!birds->birds().empty()) birdRenderer = std::make_unique<viewer::BirdRenderer>(options.shaders, VIEWER_BIRD_ASSET);
        std::cout << "Birds: " << birds->birds().size() << " in " << birds->flocks().size()
                  << (birds->flocks().size() == 1 ? " flock" : " flocks")
                  << ". On DIVE, press C to go prone, sidestep or reach cover.\n";
    }
    app.zombies = zombies ? &*zombies : nullptr;
    app.dogs = &dogs;
    app.doors = &doors;
    app.boxes = &boxes;
    app.physicsScene = &physicsScene;
    app.physics = physics;
    physicsScene.prewarmGround(app.rig.camera().position());
    app.floorplans = &floorplans;
    auto audioOptions = options.audio;
    if (audioOptions.enabled) audioOptions.sessionLocked = viewer::desktopSessionLock();
    audioOptions.minimized = glfwGetWindowAttrib(window.get(), GLFW_ICONIFIED) != 0;
    audioOptions.rain = options.weather.rain;
    if (options.weather.rain || options.weather.changing) {
        audioOptions.rainIndoors = [&app] {
            // Center a small probe on the listener, also in free flight.
            const auto eye = app.rig.camera().position();
            return app.world.insideBuilding(eye - glm::vec3(0, .01f, 0), .01f, .02f);
        };
    }
    viewer::SceneAudio audio(audioOptions);
    if (!options.weather.changing) audio.setWeather(options.weather.at(0));
    app.audio = &audio;
    app.grenades = &grenades;
    glfwSetWindowUserPointer(window.get(), &app);
    glfwSetFramebufferSizeCallback(window.get(), framebufferCallback);
    glfwSetKeyCallback(window.get(), keyCallback);
    glfwSetCursorPosCallback(window.get(), cursorCallback);
    glfwSetMouseButtonCallback(window.get(), mouseButtonCallback);
    glfwSetScrollCallback(window.get(), scrollCallback);
    glfwSetWindowFocusCallback(window.get(), focusCallback);
    glfwSetWindowIconifyCallback(window.get(), iconifyCallback);
    app.minimized = glfwGetWindowAttrib(window.get(), GLFW_ICONIFIED) != 0;
    app.focused = app.hidden || glfwGetWindowAttrib(window.get(), GLFW_FOCUSED) != 0;
    syncCursor(window.get(), app);
    showHudScreen(window.get(), options.hudScreen);
    if (!options.hidden) viewer::enableRawMouseMotion(window.get());
    const char* proneKeyName = glfwGetKeyName(GLFW_KEY_C, 0);
    std::cout << "Camera mode: " << app.rig.modeName() << "; speed: " << app.rig.speed()
              << " m/s; F1 Inventory, F2 Skills, F3 Health, F4 Map, F5 Crafting, F12 Settings, F8 free-fly, F9 walk, F10 collisions, WASD move, Space jump, Ctrl hold crouch/airborne tuck, "
              << (proneKeyName ? proneKeyName : "C")
              << " toggle prone, mouse look, F throw, G pick up, H pick up and equip, L flashlight, End frame scene, X hold to curl up, Alt handling, Caps Lock vehicle camera, J toggle car radio, K driver horn, Tab cursor, Escape mission menu\n";
    std::array<viewer::Model,viewer::weaponIds.size()> droppedModels;
    for (std::size_t i=0; i<droppedModels.size(); ++i)
        droppedModels[i] = viewer::loadModel(std::filesystem::path(VIEWER_WEAPON_ASSETS)/(std::string(viewer::weaponIds[i])+".glb"));
    viewer::GroundItems groundItems(physics);
    groundItems.instances().issueLoadout(app.inventory, app.weapons);
    collision.setItemBoxes(&groundItems.collisionBodies());
    groundItems.setModels(droppedModels);
    groundItems.calibrateStorage(app.inventory);
    groundItems.setWorldBoxes(boxes);
    auto liquidSpawn=app.rig.player().feet();
    if (!app.rig.hasPlayer()) {
        viewer::FPSController placement;
        const auto center=(model.boundsMin+model.boundsMax)*.5f;
        if (placement.spawn({center.x,model.boundsMax.y+2,center.z},collision)) liquidSpawn=placement.feet();
    }
    groundItems.addStartingLiquids(app.inventory,collision,liquidSpawn,app.rig.camera().direction());
    if (doodads) groundItems.registerPropSource(&*doodads,[&](const viewer::PhysicsProp& prop) {
        return doodads->captureItem(prop);
    },[&](const viewer::PhysicsProp& prop) { return doodads->eraseItem(prop); });
    if (zombies) groundItems.registerPropSource(&*zombies,[&](const viewer::PhysicsProp& prop) {
        return zombies->capturePropItem(prop);
    },[&](const viewer::PhysicsProp& prop) { return zombies->erasePropItem(prop); });
    viewer::StakeProjectiles stakes(groundItems,physics,collision,zombies ? &*zombies : nullptr);
    app.groundItems = &groundItems;
    std::optional<viewer::CameraOcclusion> cameraOcclusion;
    std::optional<viewer::TerrainHorizon> terrainHorizon;
    std::optional<viewer::SceneryOcclusion> sceneryOcclusion;
    viewer::prepareBuildingAppearance(model);
    viewer::Renderer renderer(model, options.shaders, trees ? &*trees : nullptr,
                              zombies ? &*zombies : nullptr, forests ? &*forests : nullptr, &dogs,
                              options.weather.treeWind || options.weather.changing, viewer::WindowGeometry::Procedural,
                              options.graphics.sunShadowResolution);
    std::optional<viewer::CropLayout> mapCrops;
    if (options.crops && !options.noTrees && options.vegetation.source != viewer::VegetationSource::None) {
        const auto textures = std::filesystem::path(VIEWER_FOREST_CONFIG).parent_path() / "assets/crops";
        mapCrops = viewer::loadCropLayout(mapSource, textures, model);
        viewer::setCropGameplay(*mapCrops,undergrowth,zombies ? &collision : nullptr);
    }
    auto mapLayers = viewer::prepareMapLayers(model, forests ? &*forests : nullptr, mapCrops ? &*mapCrops : nullptr);
    if (mapCrops) renderer.loadCrops(std::move(*mapCrops), options.cropOptions);
    app.renderer = &renderer;
    if (doodads) {
        doodads->update(app.rig.camera().position(),physicsScene,doors);
        renderer.setDoodads(*doodads,doodadModels);
    }
    renderer.setGroundItems(groundItems,droppedModels);
    renderer.setSprayPaint(collision,app.paint);
    renderer.setGripModel(viewer::loadModel(VIEWER_GRIP_MODEL));
    renderer.setVehicleAssets(std::filesystem::path(VIEWER_VEHICLES).parent_path() / "assets/vehicles/models", &collision);
    renderer.setVehicleDistanceDetail(options.vehicleDistanceDetail);
    renderer.setVehicleInstancing(options.vehicleInstancing);
    viewer::ReticleOverlay reticle(options.shaders);
    viewer::Hud hud(VIEWER_HUD_DIR, app.inventory, VIEWER_WEAPON_ASSETS);
    viewer::replay::Recorder replay(hud,reticle,options.shaders,options.replay,!options.hidden && !options.frames);
    app.replay = &replay;
    const auto setStreetTrial = [&](std::optional<viewer::GameplayWalk::Trial> trial) {
        using Trial = viewer::GameplayWalk::Trial;
        reticle.setClipping(!trial || trial == Trial::ClipOverlay);
        renderer.setAdaptiveScenery(!trial || trial == Trial::AdaptiveScenery);
        renderer.setEarlyCrowd(!trial || trial == Trial::EarlyCrowd);
        renderer.setCachedTerrainShader(!trial || trial == Trial::CachedTerrain);
        hud.setGameplayCaching(trial == Trial::CacheHud);
    };
    if (options.streetOrder) setStreetTrial(viewer::GameplayWalk::Trial::Control);
    else setStreetTrial(options.streetTrial);
    renderer.setCrowdShading(options.crowdShading);
    std::uint64_t trialFrames = 0, trialTriangles = 0;
    std::uint64_t vegetationCaptures = 0, vegetationReuses = 0;
    std::uint64_t surfaceFrames = 0, allGroups = 0;
    std::uint64_t candidates = 0, wallFrames = 0, groundFrames = 0, wallFills = 0, groundFills = 0;
    std::uint64_t terrainDraws = 0, buildingDraws = 0, vehicleDraws = 0, actorTriangles = 0;
    viewer::SleepPlan sleepPlan;
    sleepPlan.join(1);
    app.sleepPlan = &sleepPlan;
    app.rig.setDayLengthSeconds(options.dayNight.dayLengthSeconds);
    std::uint64_t sleepDamageEvents = app.vitals.damageEvents();
    std::vector<std::size_t> sleepThreatCandidates;
    hud.setGroundItems(groundItems, app.weapons, app.world);
    app.hud = &hud;
    if (const auto minimap = viewer::findMinimapSource(model)) {
        hud.setMinimap(*minimap, renderer.sceneTexture(minimap->texture), std::move(mapLayers));
        hud.setMinimapRoads(model);
    }
    const auto& playerConfig = app.rig.player().config();
    viewer::WeaponOverlay weaponOverlay(options.shaders, VIEWER_WEAPON_ASSETS,
                                       {playerConfig.height, playerConfig.eyeHeight}, viewer::playerOutfit(),
                                       app.weapons.axeItem());
    viewer::PlayerBody playerBody(physics, playerConfig.eyeHeight);
    viewer::MeleeCombat melee(physics);
    viewer::VehicleZombieCollision vehicleZombies;
    viewer::PlayerBodyRenderer bodyRenderer(options.shaders);
    {
        const auto& root = viewer::executableDirectory();
        const auto installed = root / "assets/player/human.gdr";
        const auto model = std::filesystem::exists(installed) ? installed : root / "multiplayer/assets/player/human.gdr";
        bodyRenderer.enableRig(viewer::playerModel(model, root / "private-player/human.key"), VIEWER_PLAYER_GAITS);
    }
    app.body = &playerBody; app.melee = &melee;
    viewer::MuzzleFlash muzzleFlash;
    std::size_t muzzleSlot = 0;
    glm::vec3 muzzleModelPosition{0};
    renderer.loadGrenadeModel(std::filesystem::path(VIEWER_WEAPON_ASSETS) / "he_grenade.glb");
    renderer.loadGrenadeModel(std::filesystem::path(VIEWER_WEAPON_ASSETS) / "molotov.glb", viewer::GrenadeKind::molotov);
    std::uint32_t lastExplosion = 0;
    std::cout << "Actions: 0 or key left of 1 previews Object handling in slot 0; 1-9 preview hotbar slots, wheel cycles, left click confirms; R reload\n" << app.weapons.status() << '\n';
    renderer.setTreeCulling(options.treeCulling);
    renderer.setZombieCulling(options.zombieCulling);
    renderer.setZombieDistanceDetail(options.zombieDistanceDetail);
    if (options.persistentZombieInstances && renderer.zombieCount()) {
        if (renderer.setPersistentZombieInstances(true))
            std::cout << "Using persistent buffers for distant zombie camera instances\n";
        else std::cerr << "Persistent zombie buffers unavailable, using standard uploads\n";
    }
    renderer.setZombieDrawDistance(options.zombieDrawDistance.value_or(options.zombieView ? 0.0f : 200.0f));
    app.vitals.attributes().setEyesight(options.eyesight);
    const bool playerEyesight = !options.zombieView || options.explicitEyesight;
    if (playerEyesight) {
        renderer.setPlayerAttributes(app.vitals.attributes());
        if (birdRenderer) birdRenderer->setPlayerAttributes(app.vitals.attributes());
    }
    renderer.setSceneCulling(options.sceneCulling);
    if (options.cameraOcclusion)
        renderer.setCameraOcclusion(&cameraOcclusion.emplace(model, *options.cameraOcclusion));
    if (options.terrainHorizon) renderer.setTerrainHorizon(&terrainHorizon.emplace(model));
    if (options.sceneryOcclusion || options.occlusionOrder) {
        auto& culling=sceneryOcclusion.emplace(model,options.scalarScenery);
        renderer.setSceneryOcclusion(&culling,viewer::SceneryStage::Adaptive);
        std::cout << "Scenery occlusion: " << (culling.avx2() ? "AVX2" : "scalar") << '\n';
    }
    renderer.setSunReceiverCulling(options.sunReceiverCulling);
    renderer.setDeferredTerrain(options.deferredTerrain);
    if (options.terrainMaterial) renderer.setTerrainMaterial(*options.terrainMaterial);
    if (options.beforeTerrain) renderer.setBeforeTerrain(*options.beforeTerrain);
    renderer.setRoofBatching(options.roofBatching);
    // The first target prepares wind debris even if the weather starts calm.
    renderer.configureWeather(options.weather, collision, options.sky, options.rainEffects);
    renderer.setFlashlightDust(options.flashlightDust);
    if (!streetlightPoles.empty()) renderer.setStreetlights(streetlightPoles);
    if (const auto* lamps = viewer::initializeRendererSettings(renderer, model, options.graphics, app.rig.camera(),
                                                               cars, birdRenderer.get()))
        bodyRenderer.prepareStreetlights(*lamps);
    app.distantSceneCache = renderer.distantSceneCacheEnabled();
    renderer.setVegetationCacheDistance(options.vegetationCacheDistance);
    renderer.setSurfaceBuffer(options.surfaceBuffer);
    renderer.setWallBatching(options.wallBatching);
    // The viewer also accepts independent shadow overrides for benchmarks.
    renderer.setZombieShadows(options.zombieShadows);
    renderer.setShadows(options.shadows);
    renderer.setFlashlightShadows(options.flashlightShadows);
    renderer.setTreeShadows(options.treeShadows);
    renderer.setTreeCanopyShading(options.treeCanopyShading);
    renderer.setTreeDepthOrdering(options.treeDepthOrdering);
    renderer.setTreeCardShape(options.treeCardShape, options.shrubOutlines);
    renderer.setTreeNearestFiltering(options.treeNearestFiltering);
    renderer.setTreeBillboardDistance(options.treeBillboardDistance);
    renderer.setOldForestDistance(options.oldForestDistance);
    std::optional<viewer::GpuTrees> gpuTrees;
    if (options.gpuTrees && trees && forests) {
        try {
            gpuTrees.emplace(renderer).setMode(viewer::GpuTrees::Mode::DenseForests);
            std::cout << "GPU tree selection available for dense daylight forests\n";
        } catch (const std::runtime_error& error) {
            std::cerr << error.what() << ", using CPU tree selection\n";
        }
    }
    renderer.setNight(options.night);
    renderer.setHaze(options.haze);
    renderer.setGroundFog(options.groundFog);
    viewer::Atmosphere atmosphere;
    bool fogAnchored = false;
    const auto anchorGroundFog = [&] {
        if (!fogAnchored && app.rig.walking()) {
            atmosphere.groundFog.baseHeight = app.rig.player().feet().y;
            renderer.setAtmosphere(atmosphere);
            fogAnchored = true;
        }
    };
    anchorGroundFog();
    viewer::DarkAdaptation darkAdaptation;
    double displayedHour = options.dayNight.startHour;
    if (!options.night) {
        renderer.setDayNightLighting(viewer::dayNightLighting(displayedHour, {}, {}, atmosphere));
        std::cout << "Day/night: starting hour " << displayedHour << ", full day "
                  << options.dayNight.dayLengthSeconds << " simulation seconds (0 freezes time)\n";
    }
    std::unique_ptr<viewer::CollisionDebug> debug;
    if (options.selfTest) inputSelfTest(window.get());
    if (options.selfTestFPS) fpsInputSelfTest(window.get());
    if (options.selfTest) {
        renderer.resize(800, 600);
        renderer.render(app.rig.camera());
        for (const auto mode : {viewer::Camera::ViewMode::original, viewer::Camera::ViewMode::zoom10,
                                viewer::Camera::ViewMode::zoom1})
            reticle.draw(mode, 800, 600);
        renderer.renderBlack();
        std::array<unsigned char,4> sleepPixel{};
        glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,sleepPixel.data());
        if (sleepPixel[0] || sleepPixel[1] || sleepPixel[2])
            throw std::runtime_error("Sleep frame did not clear the scene target to black");
        viewer::Renderer::checkErrors("sleep blackout self-test");
        viewer::Renderer::checkErrors("resized render target and reticle modes");
    }
    viewer::RuntimeGraphicsSettings graphics(window.get(), renderer, model, options.graphics);
    viewer::Settings preferences{graphics.settings(), {options.audio.gain, options.voice}};
    renderer.resize(graphics.renderSize().x, graphics.renderSize().y);
    viewer::releaseSceneUploadMemory(model, trees ? &*trees : nullptr, zombies ? &*zombies : nullptr,
                                     forests ? &*forests : nullptr, &dogs);
    viewer::GpuTimer gpuTimer([&replay](auto frame, double ms) { replay.gpuTime(frame,ms); });
    std::unique_ptr<viewer::FrameProfile> frameProfile;
    if (!options.frameProfile.empty()) frameProfile=std::make_unique<viewer::FrameProfile>(options.frameProfile);
    if (options.fixedStep) std::cout << "Fixed simulation step: 1/60 s per frame\n";
    double previous = glfwGetTime(), titleTime = previous;
    double previousPresentation = previous;
    auto& simulationClock = viewer::SimulationClock::instance();
    simulationClock.reset();
    double intervalRenderSeconds = 0.0;
    double intervalSimulationSeconds = 0.0;
    double intervalBehaviorSeconds = 0.0;
    viewer::zombie_profile::Profile zombieProfile;
    viewer::frame_stage_profile::Profile frameStages;
    double intervalPreparationSeconds = 0.0;
    int frameCount = 0, intervalFrames = 0;
    viewer::PlayerPresentation playerPresentation;
    playerPresentation.reset(app.rig.camera().position(), playerBody.presentationPose(app.vitals.healthState()));
    double nextDoodadSave = glfwGetTime()+5;
    std::optional<viewer::GameplayWalk> walk;
    if (options.benchmarkWalkYaw) walk.emplace(*options.benchmarkWalkYaw);
    while (!glfwWindowShouldClose(window.get())) {
        if (options.terrainOrder && frameCount % walk->terrainGroup == 0) {
            const auto group = frameCount / walk->terrainGroup;
            renderer.setDeferredTerrain((group + *options.terrainOrder) % 2 != 0);
        }
        if (options.streetOrder && frameCount >= walk->settle && (frameCount-walk->settle)%walk->period == 0) {
            const int block = (frameCount-walk->settle)/walk->period;
            const auto trial = walk->trialAt(block, *options.streetOrder);
            setStreetTrial(trial);
            std::cout << "WALK_TRIAL " << block << ' ' << walk->trials[std::size_t(trial)] << '\n';
        }
        if (options.occlusionOrder && frameCount>=walk->settle && (frameCount-walk->settle)%walk->period==0) {
            const int block=(frameCount-walk->settle)/walk->period;
            const auto stage=walk->sceneryAt(block,*options.occlusionOrder);
            renderer.setSceneryOcclusion(&*sceneryOcclusion,stage);
            std::cout << "WALK_TRIAL " << block << ' ' << walk->sceneryNames[std::size_t(stage)] << '\n';
        }
        if (walk) walk->begin(frameCount);
        // Commit last frame's UI edits before newer keyboard shortcuts.
        bool settingsChanged = false;
        if (const auto settings = hud.takeSettingsRequest()) {
            graphics.apply(settings->graphics);
            audio.setGain(settings->audio.volume);
            preferences = *settings;
            settingsChanged = true;
            app.distantSceneCache = settings->graphics.distantScenery != viewer::distantSceneryDisabledIndex;
            app.firstMouse = true;
            glfwGetFramebufferSize(window.get(), &app.width, &app.height);
        }
        // Wait before sampling input. Include the wait in CPU other time,
        // outside the simulation, render and GPU timers.
        double queueWait = 0;
        if (!app.minimized && renderer.frameQueue().limit()) {
            const double start = glfwGetTime();
            renderer.frameQueue().waitForSlot();
            queueWait = glfwGetTime() - start;
        }
        syncCursor(window.get(), app);
        glfwPollEvents();
        audio.updateWindow(app.minimized);
        if (walk) walk->input(frameCount,app.rig.camera(),app.keys[GLFW_KEY_W],app.keys[GLFW_KEY_S]);
        const auto previousDistance = graphics.settings().distantScenery;
        graphics.syncDistantScenery(app.distantSceneCache);
        preferences.graphics = graphics.settings();
        if (settingsChanged || previousDistance != preferences.graphics.distantScenery)
            viewer::writeSettings(options.settingsFile, preferences);
        hud.setSettings(preferences);
        renderer.setFlashlight(app.flashlight);
        const double now = glfwGetTime();
        const float dt = options.fixedStep?1.f/60:static_cast<float>(std::clamp(now - previous, 0.0, 0.1));
        previous = now;
        const double simulationStart = glfwGetTime();
        viewer::frame_stage_profile::Capture frameStageCapture(options.profile ? &frameStages : nullptr);
        auto interiorSupports = zombies ? zombies->physicsSupportPositions() : std::vector<glm::vec3>{};
        if (app.rig.hasPlayer() && !app.rig.walking()) interiorSupports.push_back(app.rig.player().feet());
        if (auto* windows=collision.windows())
            windows->setObservers({{app.rig.camera().position(),app.rig.camera().projection(1)[1][1]}});
        const auto floorRevision = floorplans.revision();
        interiors.stream(floorplans, groundItems, boxes, app.inventory, {app.rig.camera().position()}, interiorSupports,
                         [&](const auto& plan) { return !zombies || zombies->releaseInterior(plan); });
        if (zombies && floorRevision != floorplans.revision()) zombies->activateInteriors(floorplans);
        interiors.furnish(floorplans, collision, physicsScene, boxes, groundItems,
                         std::numeric_limits<std::size_t>::max(), {app.rig.camera().position()});
        physicsScene.prewarmGround(app.rig.camera().position());
        if (interiorZombies)
            interiorZombies->update(floorplans, *zombies, collision, {app.rig.player().feet()}, options.dayNight);
        if (doodads) doodads->update(app.rig.camera().position(),physicsScene,doors);
        const auto previousCameraPosition = playerPresentation.eye(physics->interpolationAlpha());
        bool simulated = false;
        const auto followPlayerBody = [&] {
            playerBody.follow(app.rig.camera().position(), app.rig.camera().direction(),
                !app.fall.active() && !sleepPlan.state().asleep(1) && !app.driver.occupied() && !app.weaponSwitch.pending() && !app.handling() &&
                app.weapons.slot() == viewer::punchSlot && !app.rig.player().movementState().vault);
        };
        const auto fireWeapons = [&] {
            if (app.fall.active() || (app.rig.walking() && app.keys[GLFW_KEY_X])) return;
            viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::weapons);
            if (updateWeapons(app, simulationClock.seconds())) {
                muzzleSlot = app.weapons.slot();
                muzzleModelPosition = app.weapons.equipped().config.muzzlePosition;
                muzzleFlash.fire(simulationClock.seconds(), {});
            }
        };
        const auto beforePhysics = [&](float step) {
            simulated = true;
            app.vitals.advance(step, options.dayNight, sleepPlan.state().asleep(1));
            simulationClock.advance(step);
            for (const auto& member : sleepPlan.update(simulationClock.seconds())) {
                if (member.treatInjuries) {
                    viewer::finishSleepTreatment(app.vitals.healthState(), app.inventory);
                    app.rig.setMovementHealth(app.vitals.healthState());
                }
                if (member.replenish) app.weapons.replenishReadyAccess(app.inventory);
                app.rig.setEquipmentMassKg(app.inventory.carriedMassKg());
            }
            if (zombies) zombies->setSleepTravel(sleepPlan.state().rate() > 1, collision);
            if (sleepPlan.state().asleep(1)) {
                app.kick.cancel(); app.weapons.cancelTrigger(); app.interaction.cancel();
            }
            app.displayedAnimationSeconds = options.animationTime.value_or(simulationClock.seconds());
            const auto exposure = playerWater(app);
            if ((app.rig.walking() || app.driver.occupied()) && exposure.wetChest())
                viewer::soakCarriedCloth(app.inventory);
            if (exposure.submerged()) app.weaponReload.cancel(app.weapons);
            app.weaponReload.update(app.weapons, app.inventory, simulationClock.seconds());
            app.weapons.syncAmmo(app.inventory);
            if (app.weaponSwitch.update(app.weapons, app.inventory, simulationClock.seconds())) {
                while (app.rig.camera().viewMode() != viewer::Camera::ViewMode::original)
                    app.rig.camera().cycleViewMode();
            }
            doors.activateNear(app.rig.camera().position());
            for (std::size_t i = 0; i < boxes.count(); ++i)
                if (boxes.active(i)) doors.activateNear(boxes.pose(i).center, 8);
            if (zombies)
                for (const auto id : zombies->ragdollIds())
                    doors.activateNear(glm::vec3(zombies->instances[id].transform[3]));
            physicsScene.prepare(boxes);
            groundItems.prepare(physicsScene, &doors);
            stakes.setAnimationSeconds(app.displayedAnimationSeconds);
            grenades.prepare(physicsScene, doors);

            const double behaviorStart = glfwGetTime();
            updateZombieBehavior(app, step, app.displayedAnimationSeconds, options.profile ? &zombieProfile : nullptr);
            if (zombies) for (const auto& noise : zombies->attackNoises()) emitNoise(app, noise);
            if (zombies && zombies->takeSleepTravelThreat()) sleepPlan.wake(viewer::SleepWakeReason::Threat, simulationClock.seconds());
            if (app.dogs) {
                viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::dogFetchPhysics);
                app.dogs->prepareFetchPhysics(physicsScene,&doors);
            }
            intervalBehaviorSeconds += glfwGetTime() - behaviorStart;
            // Aim from the solved start-of-step eye/fist pair, before movement
            // sets the anchor's endpoint for this same physics solve.
            followPlayerBody();
            const bool guarding = playerBody.enabled() && app.keys[GLFW_KEY_B] && app.capture &&
                viewer::hudShowsGameplay(app.hudScreen) && !app.actionSelection.open() && app.rig.walking() &&
                app.rig.player().grounded() && app.rig.player().stance() != viewer::PlayerStance::Prone;
            viewer::setPlayerGuard(playerBody, guarding, app.rig.exertion().stamina, app.vitals.healthState());
            if (guarding) app.weapons.cancelTrigger();
            melee.prepare(playerBody, zombies ? &*zombies : nullptr, app.displayedAnimationSeconds);
            if (app.weapons.slot() == viewer::punchSlot) fireWeapons();

            const auto& movingPlayer = app.rig.player();
            const viewer::UndergrowthMotion shrubBefore{movingPlayer.feet(), movingPlayer.bodyHeight(),
                movingPlayer.config().radius, movingPlayer.grounded(), false};
            moveCamera(app, step);
            app.fall.prepare(physicsScene);
            const bool canAim = !app.fall.active() && app.capture && !app.driver.occupied() && !app.handling() && !app.weaponSwitch.pending() &&
                !app.rig.player().movementState().vault && app.weapons.equipped().owned && app.vitals.health() > 0;
            app.weaponAim.update(step, canAim ? app.weapons.slot() : viewer::handlingSlot,
                app.weapons.aiming(), app.weaponReload.pending(), glm::length(glm::vec2(app.playerVelocity.x,app.playerVelocity.z)));
            app.interaction.updateGripStrength(app.vitals.healthState());
            // Throws need this step's measured velocity; firearm origins also
            // retain their existing post-movement camera position.
            if (app.weapons.slot() != viewer::punchSlot) fireWeapons();
            if (const auto hiss=app.spray.update(app.weapons,app.inventory,app.world,app.paint,
                    app.rig.camera().position(),app.rig.camera().direction(),step)) emitNoise(app,*hiss);
            if (app.rig.walking()) {
                const bool running = !app.weapons.aiming() && movingPlayer.stance() == viewer::PlayerStance::Standing &&
                    (app.keys[GLFW_KEY_LEFT_SHIFT] || app.keys[GLFW_KEY_RIGHT_SHIFT]);
                if (const auto event = undergrowthEmitter.update(step, shrubBefore,
                        {movingPlayer.feet(), movingPlayer.bodyHeight(), movingPlayer.config().radius,
                         movingPlayer.grounded(), running}, undergrowth)) {
                    emitNoise(app, event->noise);
                    audio.rustle(*event);
                }
                for (const auto& noise : movingPlayer.noises()) {
                    emitNoise(app, noise);
                    if (noise.kind == viewer::NoiseEvent::Kind::splash)
                        renderer.splash(noise.position, simulationClock.seconds(), noise.decibels > 60 ? 1.5f : 1.f);
                }
            } else undergrowthEmitter.reset();
            anchorGroundFog();
            followPlayerBody();
            if (playerBody.enabled()) {
                const auto eye = app.rig.camera().position();
                physicsScene.ensureNear(eye - glm::vec3(3), eye + glm::vec3(3));
            }
            if (app.driver.driving())
                cars.drive(*app.driver.car(), float(app.keys[GLFW_KEY_W]) - float(app.keys[GLFW_KEY_S]),
                           float(app.keys[GLFW_KEY_D]) - float(app.keys[GLFW_KEY_A]), app.keys[GLFW_KEY_SPACE]);
            if (zombies) {
                viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::wounds);
                zombies->prepareAttackPhysics(physicsScene, &doors);
                zombies->prepareScenePhysics(physicsScene);
                zombies->prepareWoundPhysics(step, app.displayedAnimationSeconds, &physicsScene);
            }
            dogs.prepareRagdolls(physicsScene,&doors);
            playerBody.beforeStep(step);
            cars.beforeStep(step, &collision.water());
            viewer::prepareVehicleScene(cars, physicsScene);
            for (const auto i : cars.simulatedCars()) {
                doors.activateNear(cars.pose(i).chassis.center, 10);
            }
            if (zombies) {
                zombieDoorCollision.prepare(doors, *zombies, collision, &boxes, &groundItems.collisionBodies());
            }
            vehicleZombies.capture(cars);
        };
        const auto afterPhysics = [&](float step) {
            if (app.fall.active()) {
                const auto damage = app.vitals.damageEvents();
                app.fall.finish(step,app.rig.player(),app.vitals,app.world);
                app.rig.camera().setPosition(app.rig.player().eyePosition());
                app.playerVelocity = app.fall.active() ? app.fall.velocity() : glm::vec3(0);
                if (app.vitals.damageEvents() != damage) app.lastDamageSeconds = simulationClock.seconds();
            }
            dogs.updateRagdolls(model.boundsMin.y-10.f);
            if (zombies) {
                vehicleZombies.resolve(cars, *zombies, collision, step, app.displayedAnimationSeconds);
                zombieDoorCollision.resolve(*zombies, app.displayedAnimationSeconds);
            }
            melee.finish(playerBody, zombies ? &*zombies : nullptr,
                         app.displayedAnimationSeconds);
            boxes.retireBelow(model.boundsMin.y - 10.f);
            groundItems.removeBelow(model.boundsMin.y - 10.f);
            const auto prior = playerBody.outcomeEvents();
            playerBody.afterStep();
            if (playerBody.outcomeEvents() != prior) {
                if (playerBody.outcome() == viewer::PunchOutcome::obstacle)
                    app.combatCamera.deflection(simulationClock.seconds());
                if (playerBody.outcome() == viewer::PunchOutcome::miss)
                    audio.punchMiss(playerBody.outcomePosition());
                else audio.impact(viewer::punchImpact(playerBody));
            }
            const auto bodyPose = playerBody.presentationPose(app.vitals.healthState());
            bodyRenderer.capturePose(bodyPose, step);
            if (zombies) {
                viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::synchronization);
                zombies->synchronizePhysics();
            }
            if (app.driver.occupied()) app.driver.updateCamera(cars, app.rig.camera(), app.world);
            for (const auto& noise : grenades.update(simulationClock.seconds(), collision, zombies ? &*zombies : nullptr,
                    app.displayedAnimationSeconds, &cars))
                emitNoise(app, noise);
            for (const auto& noise : doors.takeNoises()) emitNoise(app, noise);
            for (const auto& explosion : grenades.explosions(simulationClock.seconds())) {
                if (explosion.id <= lastExplosion) continue;
                audio.explosion(explosion.position);
                lastExplosion = explosion.id;
            }
            if (zombies) {
                viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::blood);
                zombies->updateBloodEffects(app.displayedAnimationSeconds, &collision);
            }
            if (auto* windows = collision.windows())
                for (auto point : windows->takeBreaks()) physics->impacts().glassBreak(point);
            const auto impactEvents = physics->impacts().take();
            for (const auto& noise : physics->impacts().takeNoises()) emitNoise(app, noise);
            {
                viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::audio);
                audio.setUnderwater(playerWater(app).submerged());
                audio.update(app.rig, zombies ? &*zombies : nullptr, step, &doors);
                for (const auto& impact : impactEvents) audio.impact(impact.sound);
            }
            playerPresentation.advance(app.rig.camera().position(), bodyPose);
            if (birds) {
                const auto& player = app.rig.player();
                const viewer::BirdFlockPlayer target{player.feet(), player.bodyHeight(), player.bodyRadius(),
                    app.rig.walking() && !app.driver.occupied() && app.vitals.health() > 0, player.collisionBox()};
                if (viewer::receiveBirdHits(app.vitals, player, playerBody, birds->update(step, target))) {
                    app.lastDamageSeconds = simulationClock.seconds();
                    audio.birdImpact();
                }
            }
            if (sleepPlan.state().asleep(1)) {
                const bool waterThreat = app.driver.occupied() ? cars.pose(*app.driver.car()).water.fill > 0 :
                    app.rig.player().water().swimming || app.rig.player().mouthSubmerged(collision);
                if (app.vitals.damageEvents() != sleepDamageEvents || app.vitals.health() <= 0)
                    sleepPlan.wake(viewer::SleepWakeReason::Damage, simulationClock.seconds());
                else if (waterThreat ||
                         viewer::sleepThreatNearby(zombies ? &*zombies : nullptr, app.rig.player().feet(), sleepThreatCandidates))
                    sleepPlan.wake(viewer::SleepWakeReason::Threat, simulationClock.seconds());
            }
        };
        const int sleepSteps = sleepPlan.state().rate();
        for (int sleepStep = 0; sleepStep < sleepSteps; ++sleepStep) {
            if (sleepStep && !sleepPlan.state().sleeping) break;
            physics->step(dt, beforePhysics, afterPhysics);
        }
        if (zombies) zombies->setSleepTravel(sleepPlan.state().rate() > 1, collision);
        windowSave.update(now);
        if (doodads) {
            doodads->captureChanges();
            if (now >= nextDoodadSave) {
                if (savedDoodadRevision != doodadState->revision()) {
                    doodadState->save(doodadSave);
                    savedDoodadRevision = doodadState->revision();
                }
                nextDoodadSave = now+5;
            }
        }
        const auto radio = app.vitals.health() > 0 && !sleepPlan.state().asleep(1)
            ? viewer::carRadioMix(cars, app.rig.camera().position(), app.driver.cabinCar(), audio.enabled())
            : viewer::CarRadioMix{};
        audio.setCarRadios(radio, now);
        if (audio.enabled()) {
            audio.setHorns(cars.hornMix(app.rig.camera().position()));
            if (app.spray.active()) audio.setSprayers({{1,app.rig.camera().position()}});
            else audio.setSprayers({});
        }
        if (!simulated) audio.service();
        app.displayedAnimationSeconds = options.animationTime.value_or(simulationClock.seconds());
        displayedHour = options.night ? 0.0 : options.dayNight.hourAt(simulationClock.seconds());
        auto lighting = viewer::dayNightLighting(displayedHour, {}, {}, atmosphere);
        if (!options.night && lighting.sun.direction.y < 0)
            lighting.moonPhase = options.dayNight.moonPhaseAt(simulationClock.seconds());
        const auto weather = options.weather.at(app.displayedAnimationSeconds);
        weather.applyLighting(lighting, app.displayedAnimationSeconds, options.lightning);
        if (options.weather.changing) {
            renderer.setWeather(weather);
            renderer.setAtmosphere(weather.atmosphere(atmosphere));
            audio.setWeather(weather);
        }
        if (lighting.lightning.brightness > 0) audio.lightning(lighting.lightning);
        viewer::applyMoonlight(lighting, weather, app.displayedAnimationSeconds);
        // Mouse orientation remains immediate; interpolate only solved position
        // and body snapshots so render rate never changes movement or punch work.
        const float presentationAlpha = physics->interpolationAlpha();
        if (glm::distance(app.rig.camera().position(), playerPresentation.currentEye()) > 2.f)
            playerPresentation.reset(app.rig.camera().position(), playerBody.presentationPose(app.vitals.healthState()));
        if (app.driver.occupied()) app.driver.updateCamera(cars, app.rig.camera(), app.world);
        auto presentedCamera = app.rig.camera();
        if (app.fall.active()) app.fall.pose().applyCamera(presentedCamera);
        else if (!app.driver.occupied()) presentedCamera.setPosition(playerPresentation.eye(presentationAlpha));
        const auto presentedBody = playerPresentation.pose(presentationAlpha);
        const float sway = viewer::sniperSwayScale(glm::length(glm::vec2(app.playerVelocity.x, app.playerVelocity.z)),
            app.rig.player().movementState().posture, app.rig.player().config());
        const auto meleeHits = app.swordCombat.hitEvents() + app.axeCombat.hitEvents() +
            app.craftedCombat.hitEvents() + playerBody.hitEvents() + app.kick.hitEvents();
        if (meleeHits > app.lastMeleeHitEvents) app.combatCamera.meleeHit(simulationClock.seconds());
        app.lastMeleeHitEvents = meleeHits;
        const auto viewCamera = app.combatCamera.camera(app.weaponMotion.aimCamera(presentedCamera, app.weapons.slot(),
            simulationClock.seconds(), !app.driver.occupied() && !app.handling() && app.weapons.equipped().owned, sway),
            simulationClock.seconds());
        viewer::BirdAlert birdAlert;
        if (birds && app.rig.walking() && !app.driver.occupied() && app.vitals.health() > 0) {
            const auto& player = app.rig.player();
            birdAlert = birdFeedback.update(birds->simulation().state(), 1, player.feet(),
                viewCamera.direction(), player.bodyHeight());
            audio.bird(birdAlert);
        }
        if (app.minimized || app.width <= 0 || app.height <= 0) {
            replay.pause();
            const double remaining = now + 1.0 / 60 - glfwGetTime();
            if (remaining > 0) glfwWaitEventsTimeout(remaining);
            titleTime = glfwGetTime();
            previousPresentation = titleTime;
            intervalFrames = 0;
            intervalRenderSeconds = 0.0;
            intervalSimulationSeconds = intervalBehaviorSeconds = intervalPreparationSeconds = 0.0;
            gpuTimer.takeAverageMilliseconds();
            zombieProfile = {};
            frameStages = {};
            continue;
        }
        const auto& heldWeapon = app.weapons.equipped();
        const bool handsVisible = !app.fall.active() && !sleepPlan.state().asleep(1) && !app.weaponSwitch.pending() &&
            viewCamera.viewMode() == viewer::Camera::ViewMode::original;
        const auto movement = app.rig.player().movementState();
        const bool showHandling = handsVisible && !app.driver.occupied() && app.handling() && !movement.vault;
        const auto contacts = showHandling ? viewer::handlingContacts(
            viewer::playerGrip(app.interaction, boxes, groundItems), viewCamera, boxes, groundItems) : viewer::HandContacts{};
        bool showWeapon = handsVisible && !contacts.right && heldWeapon.owned &&
            app.weapons.slot() != viewer::handlingSlot && !viewer::unarmedSlot(app.weapons.slot()) &&
            (!app.driver.occupied() || (!app.driver.busy() && !app.driver.thirdPerson() && app.weapons.slot() < 4)) &&
            viewer::weaponViewVisible(heldWeapon.config, heldWeapon.loaded, simulationClock.seconds() < heldWeapon.readyAt);
        const auto firearmSight = app.firearmSight();
        auto heldMotion=viewer::directionalMeleeSlot(app.weapons.slot()) && !app.temporaryHandling() ?
            viewer::swordMotion(app.weapons.directionalMelee().pose(simulationClock.seconds()),viewer::meleeGuard(app.weapons.slot(),app.weapons.meleeItem())) :
            app.weaponMotion.pose(app.weapons.slot(),simulationClock.seconds(),app.temporaryHandling(),firearmSight.pose);
        if (showWeapon && movement.vault) showWeapon = heldMotion.lowerForTraversal(movement.vault->progress);
        const auto escape = app.driver.traversalPose(cars);
        const bool traversing = app.fall.active() ? bodyRenderer.updatePhysical(viewer::physicalPalette(app.fall.pose().parts)) :
            bodyRenderer.updateTraversal(escape ? *escape : movement,
            {app.world, &floorplans.stairs()}, dt, viewCamera.position(),
            handsVisible && !showWeapon && (escape || (app.rig.walking() && !app.driver.occupied() &&
            (movement.vault || (!app.handling() && viewer::unarmedSlot(app.weapons.slot()))))),
            app.kick.pose(simulationClock.seconds()));
        const auto* localTorch=!movement.vault && !app.driver.occupied() && !app.weaponSwitch.pending() && !contacts.right ?
            viewer::equippedTorchItem(app.weapons,app.inventory) : nullptr;
        renderer.setFlashlight(app.flashlight && !localTorch);
        auto pointLights = grenades.lights(simulationClock.seconds());
        const bool heldLight = !app.driver.occupied() && (app.flashlight || localTorch);
        if (!sleepPlan.state().asleep(1))
            darkAdaptation.apply(lighting, dt, heldLight, viewCamera.position(), pointLights);
        renderer.setDayNightLighting(lighting);
        const auto dayNightTint = viewer::dayNightDisplayTint(lighting);
        weaponOverlay.setLighting(lighting, viewCamera);
        const auto heldFlames=weaponOverlay.torchFlames(app.weapons.slot(),localTorch,heldMotion,glm::inverse(viewCamera.view()));
        auto flash = muzzleFlash.light(simulationClock.seconds());
        flash.position = weaponOverlay.muzzlePosition(muzzleSlot, muzzleModelPosition,
            muzzleSlot == app.weapons.slot() ? heldMotion : app.weaponMotion.pose(muzzleSlot, simulationClock.seconds()));
        renderer.setMuzzleFlash(flash.transformed(glm::inverse(
            app.driver.occupied() ? app.firingCamera().view() : viewCamera.view())));
        const double preparationStart = glfwGetTime();
        intervalSimulationSeconds += preparationStart - simulationStart;
        renderer.updateDoors(doors);
        renderer.updateWindows(collision,simulationClock.seconds());
        renderer.setWaterEffects(collision.water(),simulationClock.seconds());
        renderer.updateBoxes(boxes);
        if (doodads) renderer.updateDoodads(*doodads);
        renderer.updateVehicles(cars, app.driver.car(), {}, app.driver.thirdPerson());
        renderer.setCabinWaterDepth(app.driver.cameraWaterDepth(cars));
        fireEffects.receive(grenades.molotovImpacts(simulationClock.seconds()),simulationClock.seconds(),
            simulationClock.seconds(),simulationClock.seconds(),
            {collision,physics,zombies ? &*zombies : nullptr,&dogs,&doors,app.displayedAnimationSeconds});
        renderer.setFireEffects(fireEffects,simulationClock.seconds());
        renderer.updateGrenades(grenades.poses());
        renderer.updateVegetationBlasts(grenades.explosions(simulationClock.seconds()));
        if (showWeapon && app.weapons.slot() == viewer::swordSlot)
            pointLights.push_back(weaponOverlay.swordLight(heldMotion, glm::inverse(viewCamera.view())));
        const auto heldLights=viewer::torchLights(heldFlames,simulationClock.seconds());
        pointLights.insert(pointLights.end(),heldLights.begin(),heldLights.end());
        renderer.setExplosionLights(pointLights);
        const auto renderSize = graphics.renderSize();
        app.renderSize = renderSize;
        const int renderWidth = renderSize.x, renderHeight = renderSize.y;
        renderer.resize(renderWidth, renderHeight);
        if (playerEyesight) {
            renderer.setPlayerAttributes(app.vitals.attributes());
            if (birdRenderer) birdRenderer->setPlayerAttributes(app.vitals.attributes());
        }
        if (zombies && !sleepPlan.state().asleep(1)) renderer.updateZombies(*zombies);
        std::vector<viewer::DebugVertex> overlay;
        if (app.collisionDebug) {
            if (!debug) debug = std::make_unique<viewer::CollisionDebug>(options.shaders);
            overlay = collisionOverlay(app);
        }
        intervalPreparationSeconds += glfwGetTime() - preparationStart;
        if (frameProfile) frameProfile->beginGpu();
        const auto timingFrame = gpuTimer.begin();
        const double renderStart = glfwGetTime();
        renderer.updateFloorplans(floorplans);
        if (sleepPlan.state().asleep(1)) renderer.renderBlack();
        else renderer.render(viewCamera, app.displayedAnimationSeconds, [&] {
            if (showHandling)
                weaponOverlay.drawHandling(viewCamera, float(renderWidth)/renderHeight, contacts, showWeapon);
            if (app.driver.occupied() && handsVisible && !showWeapon)
                bodyRenderer.drawDriver(app.driver,cars,renderer.drivingSeat(),viewCamera,renderWidth,renderHeight,
                                        renderer.streetlightFrame(),dayNightTint);
            else if (traversing || (!app.driver.occupied() && !app.weaponSwitch.pending() && !app.handling() &&
                               app.weapons.slot() == viewer::punchSlot))
                bodyRenderer.drawPose(presentedBody, viewCamera.projection(float(renderWidth) / renderHeight) *
                                       viewCamera.view(), renderWidth, renderHeight,
                                       (1.f - presentationAlpha) * viewer::PhysicsWorld::fixedStepSeconds,
                                       renderer.streetlightFrame(), viewCamera.direction(), dayNightTint);
            if (birdRenderer) {
                const auto cameraAtmosphere = renderer.cameraAtmosphere();
                birdRenderer->draw(viewCamera, float(renderWidth) / renderHeight,
                    app.displayedAnimationSeconds, birds->birds(), dayNightTint, &cameraAtmosphere);
            }
        }, options.fixedStep ? simulationClock.seconds() : now, [&](const glm::mat4& light) {
            if (birdRenderer) birdRenderer->drawDiveShadows(light, app.displayedAnimationSeconds,
                birds->birds(), birds->simulation().state());
        });
        if (const auto& stats = renderer.vegetationCacheStats(); stats.active && !sleepPlan.state().asleep(1)) {
            if (stats.refreshed) ++vegetationCaptures;
            else ++vegetationReuses;
        }
        if (const auto triangles = renderer.sceneStats().specializedCrowdTriangles) {
            ++trialFrames;
            trialTriangles += triangles;
        }
        if (renderer.worldShadingCacheEnabled()) {
            const auto& stats = renderer.sceneStats().world;
            candidates += stats.candidates;
            wallFrames += stats.wallPages != 0;
            groundFrames += stats.ground;
            wallFills += stats.filledWall;
            groundFills += stats.filledGround;
        }
        if (const auto& stats = renderer.sceneStats().surfaces; stats.active) {
            ++surfaceFrames;
            allGroups += stats.terrainDraws && stats.buildingDraws && stats.vehicleDraws && stats.actorTriangles;
            terrainDraws += stats.terrainDraws;
            buildingDraws += stats.buildingDraws;
            vehicleDraws += stats.vehicleDraws;
            actorTriangles += stats.actorTriangles;
        }
        if (walk) walk->sample(frameCount,renderWidth,renderHeight,renderer.distantCacheStats().active);
        if (app.collisionDebug && !sleepPlan.state().asleep(1))
            debug->draw(viewCamera, overlay, renderWidth, renderHeight);
        {
            viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::overlay);
            if (showWeapon)
                weaponOverlay.draw(app.weapons.slot(), renderWidth, renderHeight, flash,
                                   heldMotion,localTorch ? localTorch : app.weapons.craftedItem(),simulationClock.seconds(),
                                   glm::vec3(viewCamera.view()*glm::vec4(0,1,0,0)),
                                   showHandling ? viewer::WeaponHold::Lowered : viewer::WeaponHold::Equipped);
            if (!sleepPlan.state().asleep(1))
                renderer.applyTunnelVision(app.vitals.healthState().bloodLoss());
            const auto overlayViewport = renderer.beginOverlay(app.width, app.height);
            const float projectionY = viewCamera.projection(float(overlayViewport.width) / overlayViewport.height)[1][1];
            std::optional<viewer::replay::Reticle> sight;
            if (!sleepPlan.state().asleep(1) && !app.handPointer() && app.hudScreen != viewer::HudScreen::Crafting)
                sight = viewer::replay::Reticle{app.rig.camera().viewMode(),
                    viewer::inaccuracyCrosshairRadius(firearmSight.spread, projectionY), firearmSight.pose.slope * projectionY};
            replay.begin(renderer.sceneColorTexture(), overlayViewport, sight);
        }
        viewer::HudState hudState;
        hudState.seconds = simulationClock.seconds();
        hudState.gameSeconds = simulationClock.seconds();
        hudState.dayNight = options.dayNight;
        hudState.localPlayer = 1;
        hudState.sleepPlan = sleepPlan.state();
        hudState.health = app.vitals.health();
        hudState.stamina = app.rig.player().exertion().stamina;
        hudState.strain = app.rig.player().exertion().strain;
        hudState.weariness = app.vitals.weariness();
        hudState.lastDamageSeconds = app.lastDamageSeconds;
        hudState.screen = app.hudScreen;
        hudState.feet = app.driver.occupied() || app.rig.walking() ? app.rig.player().feet() : app.rig.camera().position() - glm::vec3(0, 1.65f, 0);
        hudState.forward = app.rig.camera().direction();
        hudState.position = app.driver.occupied() ? app.driver.eyePosition(cars) : app.rig.camera().position();
        hudState.yawDegrees = viewCamera.yawDegrees();
        hudState.vehicleMapHeading = app.driver.mapHeading();
        hudState.carRadio = radio.cabinPower;
        if (app.driver.occupied() && app.rig.player().water().breath == viewer::PlayerWater::fullBreath)
            hudState.movement = app.driver.status();
        else if (app.fall.active()) hudState.movement = app.keys[GLFW_KEY_X] ? "CURLED UP" : "FALLEN";
        else if (app.rig.walking() || app.driver.occupied()) hudState.movement = viewer::movementStatus(app.rig.player());
        else hudState.movement = "FREE FLY";
        hudState.mode = app.handling() ? "OBJECT HANDLING" : app.weapons.slot() >= viewer::punchSlot && !viewer::spraySlot(app.weapons.slot()) ? "SKILL" : "ITEM";
        const auto velocity = app.driver.car() ? cars.velocity(*app.driver.car()) : app.playerVelocity;
        hudState.speedMetersPerSecond = !app.driver.occupied() && !app.rig.walking() && dt > 0 ?
            glm::length(presentedCamera.position() - previousCameraPosition) / dt : glm::length(glm::vec2(velocity.x, velocity.z));
        hudState.equipment = heldWeapon.owned ? heldWeapon.config.name : "EMPTY HANDS";
        if (viewer::spraySlot(app.weapons.slot()))
            if (const auto* can=app.inventory.find(heldWeapon.itemId))
                hudState.equipment=viewer::sprayLabel(*can);
        hudState.slot = heldWeapon.owned ? static_cast<int>(app.weapons.slot()) : -1;
        if (heldWeapon.owned && app.weapons.slot() < viewer::weaponIds.size()) {
            hudState.loaded = heldWeapon.loaded;
            hudState.reserve = heldWeapon.reserve;
        }
        if (app.showHandIcon()) hudState.freehandPointer = app.cursorFraction;
        hudState.mouseCaptured = app.active() && app.capture && !app.freehandCursor();
        if (app.hudScreen == viewer::HudScreen::Health ||
            (app.hudScreen == viewer::HudScreen::Gameplay && !hudState.mouseCaptured))
            hudState.medical = app.vitals.healthState();
        hudState.objectHandling = app.handling() && !app.driver.occupied();
        hudState.handInventoryActive = app.handInventory.active();
        hudState.handAccessRemaining = app.handInventory.remaining();
        hudState.handStoreRejections = app.handInventory.rejectedStores();
        hudState.selectionSlot = app.actionSelection.selected();
        hudState.weaponSwitchRemaining = app.weaponSwitch.remaining(simulationClock.seconds());
        if (const auto* timing = app.weaponSwitch.timing()) hudState.weaponSwitchDuration = timing->total();
        hudState.reloadRemaining = app.weaponReload.remaining(simulationClock.seconds());
        hudState.reloadDuration = app.weaponReload.duration();
        if (app.driver.occupied()) hudState.prompt = app.driver.exitPrompt(cars,app.rig.camera(),app.world);
        else if (app.interaction.charging()) hudState.prompt = "Release F: throw / push";
        else if (app.interaction.grabbedWindow()) hudState.prompt = "Drag up to push or down to pull the window";
        else if (const auto grip=app.interaction.grabbedPanel())
            hudState.prompt = viewer::vehicleSlider(grip->second) ? "Drag down to lower the glass or up to raise it" :
                grip->second==viewer::VehiclePart::Trunk ? "Drag up to lift the lid or down to close it" :
                "Pull down to open the door or push up to close it";
        else if (app.interaction.grabbing()) hudState.prompt = "Right-drag: rotate; F: throw; G: pick up; H: equip";
        else if (app.rig.walking()) hudState.prompt = viewer::ContextAction::prompt(app.rig.camera(),doors,app.world,
            app.keys[GLFW_KEY_LEFT_CONTROL] || app.keys[GLFW_KEY_RIGHT_CONTROL]);
        if (hudState.prompt.empty() && app.handling()) hudState.prompt = "Hold left: drag; F: push; G: pick up; H: equip";
        hudState.birdWarning = birdAlert.warning;
        if (hudState.prompt.empty() && !app.handling() && app.weapons.slot() == viewer::punchSlot)
            hudState.prompt = viewer::punchStatus(playerBody.pose().guard,app.rig.exertion().stamina);
        if (hudState.prompt.empty() && !app.handling() && app.weapons.slot() == viewer::kickSlot)
            hudState.prompt = app.rig.walking() ? viewer::kickPrompt(movement, simulationClock.seconds() < heldWeapon.readyAt)
                                               : "Switch to walking mode to kick";
        if (hudState.prompt.empty() && viewer::directionalMeleeSlot(app.weapons.slot()))
            hudState.prompt = "Left click + drag: swing / Right click: thrust";
        {
            viewer::frame_stage_profile::Timer timer(viewer::frame_stage_profile::Stage::hud);
            replay.drawHud(hudState, app.width, app.height);
        }
        if (const auto action = hud.takeMissionMenuAction()) {
            if (*action == viewer::MissionMenuAction::Abandon) glfwSetWindowShouldClose(window.get(), GLFW_TRUE);
            else showHudScreen(window.get(), viewer::HudScreen::Gameplay);
        }
        const auto requestedScreen = hud.takeScreenRequest();
        if (const auto action = hud.takeSleepAction()) {
            const bool wantsSleep = action->kind == viewer::SleepActionKind::Suggest ||
                                    action->kind == viewer::SleepActionKind::Accept;
            const auto care = wantsSleep ? viewer::planSleepTreatment(app.vitals.healthState(), app.inventory, action->treatInjuries)
                                         : viewer::SleepTreatmentPlan{};
            if (care.blocked == viewer::SleepBlock::None && sleepPlan.apply(1, *action, simulationClock.seconds()) &&
                sleepPlan.state().ready() && !sleepPlan.state().sleeping) {
                if (!app.rig.walking() && !app.driver.occupied()) app.rig.enterWalking(app.rig.camera().position());
                if ((app.rig.walking() || app.driver.occupied()) && sleepPlan.begin(simulationClock.seconds(), options.dayNight)) {
                    sleepDamageEvents = app.vitals.damageEvents(); app.keys.fill(false); app.proneToggleQueued = false;
                    app.handInventory.release(app.interaction, groundItems, app.weapons);
                    app.interaction.cancel(); app.weapons.cancelTrigger();
                    viewer::beginSleepTreatment(app.vitals.healthState(), app.inventory, care);
                    app.rig.setMovementHealth(app.vitals.healthState());
                    app.rig.setEquipmentMassKg(app.inventory.carriedMassKg());
                }
            }
        }
        for (const auto& action : hud.takeInventoryActions()) {
            switch (action.kind) {
            case viewer::InventoryDragActionKind::SetGripBegin:
                if (app.hudScreen == viewer::HudScreen::Crafting && app.craftingDirection() &&
                    !app.weaponSwitch.pending() && !app.weaponReload.pending()) {
                    app.handInventory.finishCraftingPlacement(app.interaction,groundItems,app.weapons);
                    if (app.handInventory.active()) app.handInventory.release(app.interaction,groundItems,app.weapons);
                    groundItems.grips(app.boxes);
                    app.interaction.beginSetGrip(app.handlingCamera());
                }
                break;
            case viewer::InventoryDragActionKind::TreatInjury:
                if (!hud.inventoryDragging() && !app.handInventory.active() && !sleepPlan.state().inSleepSession(1) &&
                    viewer::applyMedicalItem(app.vitals.healthState(), app.inventory, action.item, action.injury))
                    app.rig.setMovementHealth(app.vitals.healthState());
                break;
            case viewer::InventoryDragActionKind::HandPickUp:
                if (app.handling() && !app.weaponSwitch.pending() && !app.weaponReload.pending()) {
                    app.interaction.finishSetGrip();
                    app.handInventory.begin(action.item,app.hudScreen == viewer::HudScreen::Crafting);
                }
                break;
            case viewer::InventoryDragActionKind::HandGrabWorld:
                if (app.handling() && app.craftingDirection() && app.doors && app.boxes &&
                    !app.weaponSwitch.pending() && !app.weaponReload.pending()) {
                    if (app.interaction.press(viewer::Hand::Left,app.handlingCamera(),*app.doors,*app.boxes,app.world,
                            simulationClock.seconds())) grabDoorFeedback(app);
                    if (app.interaction.takeNailDriven())
                        app.handInventory.finishCraftingPlacement(app.interaction,groundItems,app.weapons);
                }
                break;
            case viewer::InventoryDragActionKind::HandEndDrag:
                if (app.hudScreen == viewer::HudScreen::Crafting) {
                    const auto direction=app.craftingDirection(action.releasePointer);
                    if (!direction && app.interaction.settingGrip()) app.interaction.cancel();
                    else app.interaction.endCraftingDrag(viewer::interactionCamera(app.rig.camera(),direction));
                    (void)app.interaction.takeNailDriven();
                    app.handInventory.finishCraftingPlacement(app.interaction,groundItems,app.weapons);
                }
                break;
            case viewer::InventoryDragActionKind::HandStore:
                app.handInventory.store(app.interaction, groundItems, app.weapons); break;
            case viewer::InventoryDragActionKind::HandRelease:
                app.handInventory.release(app.interaction, groundItems, app.weapons); break;
            default: break; // Full inventory page already applies its operations locally.
            }
        }
        if (requestedScreen) showHudScreen(window.get(),*requestedScreen);
        const auto renderSeconds = glfwGetTime() - renderStart;
        intervalRenderSeconds += renderSeconds;
        gpuTimer.end();
        if (frameProfile) frameProfile->endGpu();
        const double renderEnd=glfwGetTime();
        // Presentation can wait for VSync, so keep it outside both render timers.
        if (!options.hidden) renderer.present(app.width, app.height);
        renderer.frameQueue().markSubmitted();
        if (!options.hidden) glfwSwapBuffers(window.get());
        else glFlush();
        if (frameCount == 0) viewer::Renderer::checkErrors("first rendered frame");
#ifndef NDEBUG
        viewer::Renderer::checkErrors("render loop");
#endif
        if (walk) walk->finish(frameCount,renderer,app.rig.camera().position(),gpuTrees && gpuTrees->active());
        ++frameCount;
        ++intervalFrames;
        const double completed = glfwGetTime();
        replay.endFrame({timingFrame,(completed-previousPresentation)*1000,(preparationStart-simulationStart)*1000,
                         (renderStart-preparationStart)*1000,renderSeconds*1000,queueWait*1000,(completed-renderEnd)*1000});
        previousPresentation = completed;
        if (frameProfile) frameProfile->record({static_cast<std::uint64_t>(frameCount),
            (renderEnd-renderStart)*1000,(preparationStart-simulationStart)*1000,
            (renderStart-preparationStart)*1000,(simulationStart-now+queueWait)*1000,(completed-renderEnd)*1000});
        const double intervalSeconds = completed - titleTime;
        if (intervalSeconds >= 1.0 && (!options.hidden || options.profile || frameProfile)) {
            const auto fps = static_cast<int>(static_cast<double>(intervalFrames) / intervalSeconds);
            const auto milliseconds = [](double value) {
                std::ostringstream text;
                text << std::fixed << std::setprecision(2) << value << " ms";
                return text.str();
            };
            const auto gpuMilliseconds = gpuTimer.takeAverageMilliseconds();
            const auto gpuTime = gpuMilliseconds ? milliseconds(*gpuMilliseconds)
                : gpuTimer.supported() ? std::string("pending") : std::string("unavailable");
            const double frameScale = 1000.0 / static_cast<double>(intervalFrames);
            const auto cpuTime = milliseconds(intervalRenderSeconds * frameScale);
            const auto simulationTime = milliseconds(intervalSimulationSeconds * frameScale);
            const auto status = app.rig.walking() ? (app.rig.player().grounded() ? " | grounded" : " | airborne") : "";
            const auto& treeStats = renderer.treeStats();
            const auto& sceneStats = renderer.sceneStats();
            // GPU instance counts stay on the device while rendering.
            const auto treeStatus = gpuTrees && gpuTrees->active() ? " | Trees GPU" : trees ?
                " | Trees " + std::to_string(treeStats.visible) + "/" + std::to_string(treeStats.total) : "";
            const auto townStatus = " | Town " + std::to_string(sceneStats.visible) + "/" + std::to_string(sceneStats.total)
                + " (" + std::to_string(sceneStats.drawCalls) + " draws)";
            const auto zombieStatus = zombies ? " | Zombies " + std::to_string(renderer.zombieVisibleCount()) + "/" +
                std::to_string(renderer.zombieCount()) +
                " (" + std::to_string(zombies->ragdollCount()) + " ragdolls)" : "";
            const auto dogStatus = dogs.instances.empty() ? "" : " | Dogs " +
                std::to_string(renderer.dogVisibleCount()) + "/" + std::to_string(dogs.instances.size());
            std::ostringstream clockStatus;
            if (!options.night) {
                const int minutes = static_cast<int>(displayedHour * 60.0);
                clockStatus << " | " << std::setfill('0') << std::setw(2) << minutes / 60
                            << ':' << std::setw(2) << minutes % 60;
            }
            std::ostringstream speedStatus;
            const float speed = app.driver.car() ? glm::length(cars.velocity(*app.driver.car())) : app.rig.speed(
                app.keys[GLFW_KEY_LEFT_SHIFT] || app.keys[GLFW_KEY_RIGHT_SHIFT]);
            speedStatus << std::fixed << std::setprecision(2) << speed;
            const auto entry = !app.driver.occupied() && app.rig.walking() ?
                viewer::vehicleApproach(cars,app.rig.camera().position(),app.rig.camera().yawDegrees(),false) : std::optional<viewer::VehicleSeatRef>{};
            const auto caption = title + " | " + (app.driver.occupied() ? app.driver.status() : app.rig.modeName()) + " | " + app.weapons.equipped().config.name
                + " | " + app.weapons.status()
                + (app.interaction.grabbing() ? " (holding)" : "") + status + " | " + std::to_string(fps)
                + " FPS | GPU " + gpuTime + " | CPU render " + cpuTime + " | CPU sim " + simulationTime + townStatus + treeStatus + zombieStatus + dogStatus + clockStatus.str() + " | " + speedStatus.str() + " m/s"
                + (entry ? " | " + viewer::vehicleEntryLabel(cars, *entry) : "");
            glfwSetWindowTitle(window.get(), caption.c_str());
            if (frameProfile && !options.profile) std::cout << caption << '\n';
            if (options.profile) {
                std::cout << caption << '\n'
                          << "CPU stages: behavior " << milliseconds(intervalBehaviorSeconds * frameScale)
                          << "; preparation " << milliseconds(intervalPreparationSeconds * frameScale);
                if (zombies) {
                    const auto& stats = zombies->behaviorStats();
                    std::cout << "; behavior pool entries " << zombies->behaviors.entries().size()
                              << "; last step " << stats.perceptionChecks << " perception checks, "
                              << stats.sightRays << " sight rays";
                    const auto& crowdStats = zombies->crowdStats();
                    std::cout << "; crowd " << crowdStats.neighborChecks << " neighbor checks, "
                              << crowdStats.steeringChecks << " steering checks, "
                              << crowdStats.budgetStops << " budget stops";
                    const auto& updates = renderer.zombieUpdateStats();
                    std::cout << "; render preparation " << updates.instances << " instances, " << updates.bounds
                              << " bounds" << (updates.full ? " (full refresh)" : " (incremental)");
                }
                std::cout << '\n';
                if (!dogs.instances.empty()) {
                    const auto hunting = std::count_if(dogs.behaviors.begin(), dogs.behaviors.end(),
                        [](const auto& behavior) { return behavior.state == viewer::DogState::hunting; });
                    std::cout << "Dogs: " << renderer.dogVisibleCount() << '/' << dogs.instances.size()
                              << " visible; " << hunting << " hunting; " << dogs.scent().activeCells()
                              << " scent cells; player bleeding " << app.vitals.bleeding() << '\n';
                }
                if (zombies) {
                    const auto& visibility = renderer.zombieVisibilityStats();
                    std::cout << "Zombie visibility: " << visibility.blocks << " blocks; visited "
                              << visibility.visitedGroups << '/' << visibility.groups << " groups; refitted "
                              << visibility.refittedGroups << " groups, " << visibility.refittedMembers
                              << " members, " << visibility.refittedBlocks << " blocks; camera/sun/flashlight group tests "
                              << visibility.cameraGroupTests << '/' << visibility.shadowGroupTests << '/'
                              << visibility.flashlightGroupTests << '\n';
                }
                frameStages.print(std::cout, intervalFrames);
                frameStages = {};
                zombieProfile.print(std::cout);
                zombieProfile = {};
            }
            titleTime = completed;
            intervalFrames = 0;
            intervalRenderSeconds = 0.0;
            intervalSimulationSeconds = intervalBehaviorSeconds = intervalPreparationSeconds = 0.0;
        }
        if (options.frames > 0 && frameCount >= options.frames) break;
    }
    if (frameProfile) {
        glFlush();
        const double deadline=glfwGetTime()+5;
        while (frameProfile->pending() && glfwGetTime()<deadline) {
            frameProfile->collect();
            if (frameProfile->pending()) glfwWaitEventsTimeout(.0005);
        }
    }
    if (options.profile) {
        frameStages.print(std::cout, intervalFrames);
        zombieProfile.print(std::cout);
    }
    app.handInventory.release(app.interaction, groundItems, app.weapons);
    windowSave.flush();
    if (doodads) {
        doodads->captureChanges();
        if (savedDoodadRevision != doodadState->revision()) doodadState->save(doodadSave);
        std::cout << "Last doodad frame: " << renderer.doodadVisibleCount() << '/'
                  << doodads->instances().size() << " visible; " << doodads->cellCount()
                  << " cached cells, " << doodads->activeBodyCount() << " physical props; "
                  << doodadState->changes().size() << " saved poses\n";
    }
    if (!options.screenshot.empty()) renderer.writeScreenshot(options.screenshot);
    if (options.vegetationCacheDistance)
        std::cout << "Vegetation cache at " << options.vegetationCacheDistance << " m over " << frameCount
                  << " frames, " << vegetationCaptures << " captures, " << vegetationReuses << " reuses\n";
    if (renderer.worldShadingCacheEnabled() && (walk || options.profile || !options.frameProfile.empty()))
        std::cout << "World shading over " << frameCount << " frames, " << candidates << " wall candidates, "
                  << wallFrames << " wall frames, " << wallFills << " wall fills, "
                  << groundFrames << " ground frames, " << groundFills << " ground fills\n";
    if (options.surfaceBuffer)
        std::cout << "Surface buffer used in " << surfaceFrames << '/' << frameCount << " frames, "
                  << allGroups << " with all four groups submitted, " << terrainDraws << " terrain batch draws, "
                  << buildingDraws << " building batch draws, " << vehicleDraws << " opaque vehicle draws, "
                  << actorTriangles << " actor triangles\n";
    if (options.crowdShading == viewer::CrowdShading::TriangleIds ||
        (options.crowdShading == viewer::CrowdShading::OpaqueForward && (walk || options.profile || !options.frameProfile.empty())))
        std::cout << (options.crowdShading == viewer::CrowdShading::TriangleIds ?
                      "Visibility buffer" : "Opaque forward shader") << " used in " << trialFrames << '/'
                  << frameCount << " frames, " << trialTriangles << " triangles submitted\n";
    if (trees) {
        if (gpuTrees) {
            gpuTrees->readStats();
            std::cout << "Last tree selection: " << (gpuTrees->active() ? "GPU" : "CPU") << '\n';
        }
        const auto& stats = renderer.treeStats();
        std::cout << "Last tree frame: " << stats.visible << '/' << stats.total << " visible, "
                  << stats.drawCalls << " instanced draw calls\n";
    }
    if (forests) {
        const auto& stats = renderer.forestStats();
        std::cout << "Last forest frame: " << stats.volumes << " visible volumes, "
                  << stats.drawCalls << " material batches, "
                  << stats.detailedPatches << '/' << stats.patches << " patches using individual trees\n";
    }
    const auto& sceneStats = renderer.sceneStats();
    std::cout << "Last town frame: " << sceneStats.visible << '/' << sceneStats.total << " visible, "
              << sceneStats.drawCalls << " draw calls\n";
    if (!dogs.instances.empty()) std::cout << "Last dog frame: " << renderer.dogVisibleCount() << '/'
                                          << dogs.instances.size() << " visible instances\n";
    if (zombies) std::cout << "Last zombie frame: " << renderer.zombieVisibleCount() << '/' << renderer.zombieCount()
                          << " visible instances, "
                          << zombies->ragdollCount() << " ragdolls, " << renderer.zombieDrawCalls()
                          << " instanced draw calls\n";
    if (zombies) {
        const auto& stats = renderer.zombieRenderStats();
        if (options.persistentZombieInstances)
            std::cout << "Last zombie frame used " << stats.mappedInstances << " directly mapped instances\n";
        std::cout << "Zombie detail: camera LOD0/1/2/3 " << stats.cameraLevels[0] << '/' << stats.cameraLevels[1]
                  << '/' << stats.cameraLevels[2] << '/' << stats.cameraLevels[3]
                  << "; " << stats.cameraTriangles << " camera triangles, " << stats.shadowTriangles
                  << " sun shadow triangles, " << stats.flashlightTriangles << " flashlight triangles; " << stats.distanceCulled
                  << " distance culled after frustum; " << renderer.zombieVisibilityStats().cameraRegionRejectedGroups
                  << " groups rejected by camera distance\n";
    }
    replay.finish(&gpuTimer);
    viewer::Renderer::checkErrors("shutdown");
    std::cout << "Rendered " << frameCount << " frames successfully\n";
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    std::cout << std::unitbuf;
    try {
        const auto settingsFile = viewer::settingsPath();
        auto options = parseOptions(argc, argv, viewer::readSettings(settingsFile));
        options.settingsFile = settingsFile;
        if (options.help) { printHelp(); return 0; }
        return run(options);
    } catch (const std::exception& error) {
        std::cerr << "godollo_viewer: " << error.what() << '\n';
        return 1;
    }
}
