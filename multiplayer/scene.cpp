#include "compressed_map.hpp"
#include "prepared_map.hpp"
#include "crop_cover.hpp"
#include "scene.hpp"
#include "scene_preload.hpp"
#include "zombie_models.hpp"
#include "zombie_placement.hpp"
#include <future>
#include "arena.hpp"
#include "campaign.hpp"
#include "arena_level.hpp"
#include "asset_validation.hpp"
#include "file_fingerprint.hpp"
#include "furniture.hpp"
#include "prefab_floorplan.hpp"
#include "shop_floorplan.hpp"
#include "industrial_floorplan.hpp"
#include "acoustics.hpp"
#include "inventory/inventory_config.hpp"
#include "skills/skills_config.hpp"
#include "guardrail_layer.hpp"
#include "water_layer.hpp"
#include "model_merge.hpp"
#include "pole_layer.hpp"
#include "zombie_navigation.hpp"
#include <openssl/evp.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <cctype>

namespace multiplayer {
void applySettingsDefaults(Options& options, const viewer::Settings& settings) {
    options.graphics = settings.graphics;
    options.audioSettings = settings.audio;
    options.display.fullscreen = settings.graphics.fullscreen;
    options.display.resolution = viewer::renderResolutions.at(settings.graphics.resolution);
}
Options parseOptions(int argc, char** argv, bool server, const std::optional<viewer::Settings>& settingsDefaults) {
    Options o;
    if (!server && settingsDefaults) applySettingsDefaults(o, *settingsDefaults);
    auto next = [&](int& i) -> std::string {
        if (++i >= argc) throw std::runtime_error("Missing option value");
        return argv[i];
    };
    auto number = [&](int& i) {
        const auto s = next(i); std::size_t end = 0; const double n = std::stod(s, &end);
        if (end != s.size() || !std::isfinite(n)) throw std::runtime_error("Invalid numeric option");
        return n;
    };
    bool map = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--connect" && !server) o.address = next(i);
        else if (arg == "--port") {
            const auto n = number(i);
            if (n < 1 || n > 65535 || std::floor(n) != n) throw std::runtime_error("Invalid port");
            o.port = static_cast<std::uint16_t>(n);
        } else if (arg == "--arena") {
            o.arenaMode = true;
        } else if (arg == "--spawn") {
            const auto x = number(i), z = number(i);
            if (std::abs(x) > 1e7 || std::abs(z) > 1e7) throw std::runtime_error("Spawn outside local frame");
            o.spawn = glm::vec2(x, z);
        } else if (arg == "--zombies") o.zombieAssets = next(i);
        else if (arg == "--dogs") o.dogAssets = next(i);
        else if (arg == "--no-dogs") o.dogCount = 0;
        else if (arg == "--dog-count") {
            const auto n = number(i);
            if (n < 0 || n > viewer::maxDogs || std::floor(n) != n) throw std::runtime_error("Invalid dog count");
            o.dogCount = static_cast<std::size_t>(n);
        }
        else if (arg == "--birds") o.birds = true;
        else if (arg == "--no-birds") o.birds = false;
        else if (arg == "--no-zombie-perception" && server) o.zombiePerception = false;
        else if (arg == "--zombie-count") {
            const auto n = number(i);
            if (n < 0 || n > maxOutdoorZombies || std::floor(n) != n) throw std::runtime_error("Invalid zombie count");
            o.zombieCount = static_cast<std::size_t>(n);
        } else if (arg == "--zombie-radius") {
            const auto n = number(i);
            if (n < 5 || n > 1000) throw std::runtime_error("Invalid zombie radius");
            o.zombieRadius = static_cast<float>(n);
        } else if (arg == "--vegetation") o.vegetation.select(next(i));
        else if (arg == "--time-of-day" || arg == "--day-length") {
            const auto n = number(i);
            if (n < 0 || (arg == "--time-of-day" ? n >= 24 : (n > 0 && n < 1) || n > 86400))
                throw std::runtime_error("Invalid day/night setting");
            if (arg == "--time-of-day") o.dayNight.startHour = n;
            else o.dayNight.dayLengthSeconds = n;
        }
        else if (arg == "--forests" || arg == "--forest")
            throw std::runtime_error("--forests was removed; use --vegetation");
        else if (arg == "--no-trees") o.trees = o.forests = false;
        else if (arg == "--no-forests") o.forests = false;
        else if (arg == "--no-cars") o.cars = false;
        else if (arg == "--seconds") {
            o.seconds = number(i);
            if (o.seconds <= 0 || o.seconds > 86400) throw std::runtime_error("Invalid duration");
        } else if (arg == "--lag-ms") {
            const auto n = number(i);
            if (n < 0 || n > 2000) throw std::runtime_error("Invalid artificial lag");
            o.fakeLagMs = static_cast<float>(n);
        } else if (arg == "--loss-percent") {
            const auto n = number(i);
            if (n < 0 || n > 50) throw std::runtime_error("Invalid artificial loss");
            o.fakeLossPercent = static_cast<float>(n);
        } else if (arg == "--headless" && !server) o.headless = true;
        else if (arg == "--fullscreen" && !server) o.display.fullscreen = true;
        else if (arg == "--windowed" && !server) o.display.fullscreen = false;
        else if (arg == "--resolution" && !server) {
            const auto value = next(i);
            if (value == "960x540") o.display.resolution = glm::ivec2(960, 540);
            else if (value == "1280x720") o.display.resolution = glm::ivec2(1280, 720);
            else if (value == "1920x1080") o.display.resolution = glm::ivec2(1920, 1080);
            else throw std::runtime_error("--resolution requires 960x540, 1280x720 or 1920x1080");
        }
        else if (arg == "--replay" && !server) o.replay.enabled = true;
        else if (arg == "--no-replay" && !server) o.replay.enabled = false;
        else if (arg == "--replay-fps" && !server) o.replay.setRate(next(i));
        else if (arg == "--save-replay" && !server) o.replay.saveOnExit(next(i));
        else if (arg == "--no-audio" && !server) o.audio = false;
        else if (arg == "--weather" && !server) o.weather.changing = true;
        else if (arg == "--no-weather" && !server) o.weather.changing = false;
        else if (arg == "--no-lightning" && !server) o.lightning = false;
        else if (arg == "--rain" && !server) o.weather.rain = true;
        else if (arg == "--no-puddles" && !server) o.rainEffects.puddles = false;
        else if (arg == "--no-roof-runoff" && !server) o.rainEffects.roofRunoff = false;
        else if (arg == "--no-tire-spray" && !server) o.rainEffects.tireSpray = false;
        else if (arg == "--clouds" && !server) o.weather.clouds = true;
        else if (arg == "--tree-wind" && !server) o.weather.treeWind = true;
        else if (arg == "--wind-debris" && !server) o.weather.windDebris = true;
        else if (arg == "--fog-patches" && !server) o.weather.fogPatches = true;
        else if (arg == "--streetlights" && !server) o.streetlights = true;
        else if (arg == "--no-streetlights" && !server) o.streetlights = false;
        else if (arg == "--distant-scene-cache" && !server) o.graphics.distantScenery = viewer::distantSceneryShortcutIndex;
        else if (arg == "--predictive-scenery" && !server) o.graphics.predictiveScenery = true;
        else if (arg == "--no-predictive-scenery" && !server) o.graphics.predictiveScenery = false;
        else if (arg == "--gpu-queue-limit" && !server) o.graphics.gpuQueueLimit = viewer::parseGpuQueueLimit(next(i));
        else if (arg == "--no-indoor-wall-occlusion" && !server) o.indoorWallOcclusion = false;
        else if (arg == "--scenery-occlusion" && !server) o.sceneryOcclusion = true;
        else if (arg == "--scalar-scenery-occlusion" && !server) o.sceneryOcclusion = o.scalarScenery = true;
        else if (arg == "--no-terrain-horizon" && !server) o.terrainHorizon = false;
        else if (arg == "--no-sun-receiver-culling" && !server) o.sunReceiverCulling = false;
        else if (arg == "--hidden" && !server) o.hidden = true;
        else if (arg == "--look" && !server) {
            const auto yaw = number(i), pitch = number(i);
            if (std::abs(yaw) > 180 || std::abs(pitch) > 89) throw std::runtime_error("Invalid camera orientation");
            o.look = {yaw, pitch};
            o.explicitLook = true;
        }
        else if (arg == "--bot" && !server) o.bot = true;
        else if (arg == "--screenshot" && !server) o.screenshot = next(i);
        else if (arg == "--help") {
            std::cout << (server ? "godollo_server" : "godollo_client") << " [map.glb.gdmap|map.glb|map.glb.zst] "
                << (server ? "[--port 27020] [--no-zombie-perception]" : "[--connect 127.0.0.1:27020] [--fullscreen|--windowed] [--resolution WxH] [--headless] [--hidden] [--bot] [--no-audio] [--look YAW PITCH] [--screenshot FILE]")
                << "\nShared: --dogs PATH --dog-count N (0.." << viewer::maxDogs << ") --no-dogs --spawn X Z --zombies PATH --zombie-count N --zombie-radius METERS\n"
                   "        --vegetation osm-tuned2|orthophoto|osm|sentinel-astra|none\n"
                   "        --no-trees --no-forests --no-cars --seconds N --lag-ms N --loss-percent N\n"
                   "        --birds enables server-owned deterministic flocks; --no-birds disables them\n"
                   "        --time-of-day H --day-length S (0 freezes time)\n"
                   "        --arena starts the enclosed axe-only survival arena\n";
            if (!server) std::cout << "Client: --distant-scene-cache sets the 1 km default. F7 toggles it, F12 selects the mode\n"
                                  << "        --[no-]predictive-scenery looks ahead during turns (default on)\n"
                                  << "        --gpu-queue-limit N limits outstanding GPU frames to 1, 2 or 3 (0 for driver, default)\n"
                                  << "        --weather changes weather over time (default outside the arena)\n"
                                  << "        --no-weather disables the forecast and keeps explicit effects\n"
                                  << "        --no-lightning disables storm flashes, bolts and thunder\n"
                                  << "        --rain keeps local rain, splashes, roof runoff, wet roads, puddles and tire spray on\n"
                                  << "        --no-puddles, --no-tire-spray and --no-roof-runoff disable those effects independently\n"
                                  << "        --clouds enables drifting clouds in the sky\n"
                                  << "        --tree-wind enables wind in nearby trees and shrubs\n"
                                  << "        --wind-debris enables wind-blown leaves and scraps of paper\n"
                                  << "        --fog-patches enables drifting patches of ground mist\n"
                                  << "        --no-streetlights disables mapped night lamps (on by default)\n"
                                  << "        --no-indoor-wall-occlusion disables indoor camera culling for comparison\n"
                                  << "        --scenery-occlusion or --scalar-scenery-occlusion culls hidden distant cache ranges\n"
                                  << "        --no-terrain-horizon disables terrain ridge culling of buildings\n"
                                  << "        --no-sun-receiver-culling disables sunlight receiver culling\n";
            if (!server) std::cout << viewer::replay::help;
            std::exit(0);
        } else if (!arg.empty() && arg[0] != '-' && !map) { o.map = arg; map = true; }
        else throw std::runtime_error("Unknown option: " + arg);
    }
    if (o.replay.onExit && (o.headless || !o.replay.enabled.value_or(false)))
        throw std::runtime_error("--save-replay needs a graphical client with recording enabled");
    if (o.arenaMode) configureArenaSession(o);
    if (viewer::logicalMapPath(o.map).extension() != ".glb") throw std::runtime_error("Multiplayer requires a self-contained GLB or prepared map");
    o.graphics.fullscreen = o.display.fullscreen;
    for (std::size_t i = 0; i < viewer::renderResolutions.size(); ++i)
        if (viewer::renderResolutions[i] == o.display.renderSize()) o.graphics.resolution = static_cast<int>(i);
    return o;
}

std::string sceneFingerprint(const Options& o, std::size_t count, glm::vec3 spawnEye,
                             const std::vector<std::filesystem::path>& content,
                             const std::string& generatedGeometryFingerprint,
                             const viewer::MapSource* map) {
    // Fixed-width little-endian settings avoid platform/locale-dependent float formatting.
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    std::string identity;
    const auto integer = [&](std::uint32_t value) {
        for (unsigned int shift = 0; shift < 32; shift += 8)
            identity.push_back(static_cast<char>((value >> shift) & 255));
    };
    const auto number = [&](float value) {
        if (value == 0) value = 0; // Canonicalize signed zero too.
        std::uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        integer(bits);
    };
    integer(protocolVersion);
    identity += "native-furniture";
    integer(viewer::furnitureCatalogVersion);
    identity += "prefab-interiors";
    integer(viewer::prefabFloorplanVersion);
    identity += "shop-interiors";
    integer(viewer::shopFloorplanVersion);
    identity += "industrial-interiors";
    integer(viewer::industrialFloorplanVersion);
    integer(static_cast<std::uint32_t>(count));
    integer(static_cast<std::uint32_t>(o.dogCount));
    number(o.zombieRadius);
    number(spawnEye.x); number(spawnEye.y); number(spawnEye.z);
    number(static_cast<float>(o.dayNight.startHour)); number(static_cast<float>(o.dayNight.dayLengthSeconds));
    identity.push_back(o.trees && o.vegetation.source != viewer::VegetationSource::None ? '\1' : '\0');
    identity.push_back(o.forests && o.vegetation.source != viewer::VegetationSource::None ? '\1' : '\0');
    // Preserve the default session identity; disabled cars must also differ
    // on maps without a placement sidecar (which normally spawn a fallback car).
    if (!o.cars) identity += "no-cars";
    if (o.raceMode) identity += "race";
    if (o.campaignMode) identity += "campaign-mariabesnyo-v1";
    if (o.arenaMode) {
        if (generatedGeometryFingerprint.size()!=64) throw std::runtime_error("Arena has no geometry fingerprint");
        identity += "arena-v" + std::to_string(viewer::arenaLevelVersion) + generatedGeometryFingerprint;
    }
    if (o.proceduralRace) {
        validateProceduralRaceDescriptor(*o.proceduralRace);
        if (generatedGeometryFingerprint.size() != 64)
            throw std::runtime_error("Generated terrain geometry must be fingerprinted before joining");
        identity += "procedural-terrain";
        integer(o.proceduralRace->version); integer(o.proceduralRace->seed);
        integer(o.proceduralRace->laps); integer(o.proceduralRace->players);
        integer(static_cast<std::uint32_t>(o.proceduralRace->vehicle.size()));
        identity += o.proceduralRace->vehicle;
        identity += generatedGeometryFingerprint;
    }
    // File hashes are fixed-width hex strings; paths are deliberately excluded.
    if (map && !map->path().empty()) identity += map->sha256();
    for (const auto& file : content) identity += viewer::fileSha256(file);
    unsigned char digest[EVP_MAX_MD_SIZE]; unsigned int bytes = 0;
    if (EVP_Digest(identity.data(), identity.size(), digest, &bytes, EVP_sha256(), nullptr) != 1)
        throw std::runtime_error("Cannot hash multiplayer content");
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (unsigned int i = 0; i < bytes; ++i) {
        result.push_back(hex[digest[i] >> 4]);
        result.push_back(hex[digest[i] & 15]);
    }
    return result;
}

Scene::Scene(const Options& o, const ZombiePopulationLoader& populationLoader,
             const std::optional<viewer::ZombieScenarioConfig::Player>& playerSpawn, SceneRole role,
             const DogPopulationLoader& dogPopulationLoader, const std::optional<viewer::RaceScenarioConfig>& raceConfig,
             ScenePreload* preload) :
    mapSource(o.proceduralRace || o.arenaMode ? std::filesystem::path{} : o.map),
    physics(std::make_shared<viewer::PhysicsWorld>(resourceRoot() / "storage",
        role == SceneRole::Authority ? viewer::PhysicsWorld::simulationWorkers() : 1u)),
    dayNight(o.dayNight),
    initialWeapons(o.campaignMode ? campaignWeapons(resourceRoot()) : o.arenaMode ? arenaWeapons(resourceRoot(),arenaInventory(resourceRoot())) :
        viewer::Weapons(resourceRoot() / "storage/weapons", resourceRoot() / "inventory.toml", true)),
    initialInventory(o.campaignMode ? campaignInventory(resourceRoot()) : o.arenaMode ? arenaInventory(resourceRoot()) : viewer::loadPlayerInventory(resourceRoot())) {
    arenaMode = o.arenaMode;
    campaignMode = o.campaignMode;
    if (arenaMode && (o.raceMode || o.proceduralRace || !o.sessionLevel.empty() || populationLoader || raceConfig ||
        o.cars || o.trees || o.forests || o.birds || o.dogCount || o.zombieCount != arenaZombieCapacity))
        throw std::runtime_error("Conflicting arena session settings");
    const auto vegetation = o.proceduralRace || arenaMode ? viewer::VegetationPaths{} :
        viewer::vegetationPaths(o.vegetation, o.map, resourceRoot() / "forest_patches.json");
    auto menuMap = preload ? preload->take(mapSource.path(), o.trees ? vegetation.trees : std::filesystem::path{}) : nullptr;
    if (menuMap) {
        mapSource = std::move(menuMap->source);
        model = std::move(menuMap->model);
    } else if (arenaMode) model = viewer::buildArenaLevel();
    else if (!o.proceduralRace) model = viewer::loadSceneMap(mapSource, true);

    std::string generatedGeometryFingerprint;
    if (arenaMode) generatedGeometryFingerprint=viewer::arenaLevelFingerprint(model);
    if (o.proceduralRace) {
        if (!o.raceMode || !o.cars || !o.sessionLevel.empty() || o.zombieCount || o.dogCount || raceConfig)
            throw std::runtime_error("Conflicting procedural race session settings");
        if (role == SceneRole::Replica && !o.proceduralRaceData)
            throw std::runtime_error("Procedural race terrain must be received from the host before loading");
        auto generated = role == SceneRole::Authority ? generateSessionRace(*o.proceduralRace) :
            buildSessionRace(*o.proceduralRace, *o.proceduralRaceData);
        model = std::move(generated.model);
        race = std::move(generated.race);
        proceduralRaceData = std::move(generated.data);
        generatedGeometryFingerprint = std::move(generated.geometryFingerprint);
    } else if (o.proceduralRaceData) throw std::runtime_error("Procedural terrain has no race descriptor");
    if (o.zombieCount > (role == SceneRole::Replica ? maxZombies : maxOutdoorZombies))
        throw std::runtime_error("Zombie population exceeds multiplayer capacity");
    static_assert(maxZombies == maxOutdoorZombies + viewer::interiorZombieReserve);
    std::vector<std::filesystem::path> content;
    const auto adjacent = [&](const char* name) { return o.map.parent_path() / name; };
    if (!o.proceduralRace && !arenaMode && std::filesystem::exists(adjacent("poles.instances.json"))) {
        viewer::appendPoleLayer(model, viewer::loadPoleLayer(adjacent("poles.instances.json"), mapSource));
        content.push_back(adjacent("poles.instances.json"));
    }
    if (!o.proceduralRace && !arenaMode && std::filesystem::exists(adjacent("guardrails.glb"))) {
        viewer::appendStaticModel(model, viewer::loadGuardrailLayer(adjacent("guardrails.glb"), mapSource).model);
        content.push_back(adjacent("guardrails.glb"));
    }
    doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(model), physics,
                                             viewer::loadDoorConfig(resourceRoot() / "doors.toml"), role == SceneRole::Replica);
    boxes = std::make_unique<viewer::BoxLayer>(physics);
    groundItems = std::make_unique<viewer::GroundItems>(physics, role == SceneRole::Replica);
    for (std::size_t i = 0; i < groundModels.size(); ++i)
        groundModels[i] = viewer::loadModel(weaponModelDirectory() / (std::string(viewer::weaponIds[i]) + ".glb"));
    groundItems->setModels(groundModels);
    groundItems->calibrateStorage(initialInventory);
    groundItems->setWorldBoxes(*boxes);
    groundItems->registerPropSource(&zombies,[this](const viewer::PhysicsProp& prop) {
        return zombies.capturePropItem(prop);
    },[this](const viewer::PhysicsProp& prop) { return zombies.erasePropItem(prop); });
    grenades = std::make_unique<viewer::Grenades>(physics);

    vehicles = std::make_unique<viewer::VehicleLayer>(physics, viewer::loadVehicleConfigs(resourceRoot() / "vehicles"));
    if (!o.proceduralRace) race = raceConfig;
    if (o.cars && !o.raceMode && !o.proceduralRace) {
        vehiclePlacements = viewer::loadVehiclePlacements(mapSource);
        if (vehiclePlacements) content.push_back(adjacent("abandoned_cars.instances.json"));
    } else {
        // An explicitly empty population also suppresses the server's fallback car.
        vehiclePlacements.emplace();
    }
    if (o.trees && !vegetation.trees.empty() &&
            (vegetation.requireTrees || std::filesystem::exists(vegetation.trees))) {
        trees = menuMap && menuMap->trees ?
            viewer::buildTreeLayer(std::move(*menuMap->trees), role == SceneRole::Replica) :
            viewer::loadTreeLayer(vegetation.trees, mapSource, role == SceneRole::Replica);
        content.push_back(vegetation.trees);
    }
    if (!o.proceduralRace && !arenaMode && std::filesystem::exists(adjacent("water.glb"))) {
        viewer::applyWaterLayer(model, adjacent("water.glb"), mapSource, trees ? &*trees : nullptr);
        content.push_back(adjacent("water.glb"));
    }

    // Water is the last terrain edit. From here through placement the model
    // is read-only. Independent file work overlaps the static collision build.
    const auto extent = model.boundsMax - model.boundsMin;
    birdsEnabled = o.birds;
    const std::size_t count = role == SceneRole::Replica && o.replicaZombieCount ? *o.replicaZombieCount :
        arenaMode || campaignMode || populationLoader || (extent.x >= 100 && extent.z >= 100) ? o.zombieCount : 0;
    if (count > maxZombies) throw std::runtime_error("Zombie population exceeds multiplayer capacity");
    // Reserve once for the session; do not classify/generate every house here.
    const auto dormant = role == SceneRole::Authority && count && doors->count() && !campaignMode ? viewer::interiorZombieReserve : 0;
    if (count > maxZombies - dormant) throw std::runtime_error("Zombie population exceeds multiplayer capacity");
    auto characters = count ? viewer::zombieModelFiles(o.zombieAssets) : std::vector<std::filesystem::path>{};
    for (const auto& file : characters)
        if (file.extension() != ".glb") throw std::runtime_error("Multiplayer requires self-contained GLB zombie assets");
    viewer::ZombieModelLoad models(std::move(characters), count + dormant, true);
    std::future<viewer::CropLayout> cropTask;
    std::optional<viewer::CropLayout> layout;
    if (o.trees && o.vegetation.source != viewer::VegetationSource::None &&
        !mapSource.path().empty() && std::filesystem::exists(adjacent("osm/crops.json"))) {
        cropTask = std::async(std::launch::async | std::launch::deferred, [this] {
            return viewer::loadCropLayout(mapSource, resourceRoot() / "assets/crops", model);
        });
    }
    const auto& forestConfig = vegetation.forests;
    const bool plantForest = o.trees && o.forests && !forestConfig.empty() &&
        (vegetation.requireForests || (model.geographicFrame && std::filesystem::exists(forestConfig)));
    // The overlay experiment includes extra road/rail faces only in gameplay.
    collision = std::make_unique<viewer::CollisionWorld>(model, std::vector<viewer::TrunkCollider>{},
        doors.get(), !plantForest && o.collideTerrainOverlays);
    if (cropTask.valid()) layout.emplace(cropTask.get());
    if (plantForest) {
        if (!trees) trees.emplace();
        // The crop layout already indexes the same published terrain triangles.
        forests = viewer::loadForestLayer(forestConfig, mapSource, model, *collision, *trees,
            role == SceneRole::Replica, layout ? layout->ground : viewer::ForestGround{});
        if (o.collideTerrainOverlays) {
            collision.reset();
            collision = std::make_unique<viewer::CollisionWorld>(model, std::vector<viewer::TrunkCollider>{},
                doors.get(), true);
        }
        content.push_back(forestConfig);
    }
    if (trees) {
        for (const auto& asset : trees->assets) content.push_back(asset.path);
        viewer::installTreeTrunks(*collision, *trees);
        undergrowth = viewer::UndergrowthIndex(*trees);
    }
    collision->encloseMap();
    collision->enableWindows(model);
    if (trees && role == SceneRole::Authority) collision->setShrubCover(*trees);
    collision->setBoxes(boxes.get());
    collision->setItemBoxes(&groundItems->collisionBodies());
    collision->setVehicles(vehicles.get());
    floorplans = std::make_unique<viewer::FloorplanLayer>(model, *doors, *collision);
    const auto center = (model.boundsMin + model.boundsMax) * .5f;
    const auto scenarioSpawn = o.proceduralRace ? race->starts.front().position :
        playerSpawn ? glm::vec2(playerSpawn->spawn[0], playerSpawn->spawn[1]) : glm::vec2(center.x, center.z);
    const auto spawn = o.spawn.value_or(scenarioSpawn);
    if (playerSpawn) spawnOrientation = {playerSpawn->orientation[0], playerSpawn->orientation[1]};
    if (o.proceduralRace) spawnOrientation = {race->starts.front().yawDegrees, 0};
    if (arenaMode) spawnOrientation = {90,0};
    viewer::FPSController player;
    if (!player.spawn({spawn.x, model.boundsMax.y + 2, spawn.y}, *collision))
        throw std::runtime_error("No safe spawn near requested location");
    spawnEye = player.eyePosition();
    if (role==SceneRole::Authority && !arenaMode && !campaignMode) {
        const float yaw=glm::radians(spawnOrientation.x);
        groundItems->addStartingLiquids(initialInventory,*collision,player.feet(),{std::cos(yaw),0,std::sin(yaw)});
    }
    if (layout) {
        content.push_back(adjacent("osm/crops.json"));
        for (const auto& mask : layout->masks)
            if (!mask.empty()) content.push_back(mask);
        if (role == SceneRole::Authority)
            viewer::setCropGameplay(std::move(*layout),undergrowth,count ? collision.get() : nullptr);
        else if (!o.headless) {
            if (o.audio) viewer::setCropGameplay(*layout,undergrowth,nullptr);
            crops = std::move(*layout);
        }
    }
    if (dormant) interiorZombies = std::make_unique<viewer::InteriorZombies>(count, dormant);
    if (count) {
        if (role == SceneRole::Replica) {
            // Positions arrive over the network. Hidden slots need no placement
            // search or population-sized simulation indexes on the client.
            zombies = models.place(std::vector<glm::mat4>(count, glm::mat4(1)), true, 0);
        } else if (arenaMode || campaignMode) {
            zombies = models.place({}, false, count);
            zombies.boundsMin = model.boundsMin;
            zombies.boundsMax = model.boundsMax;
        } else if (populationLoader) {
            zombies = populationLoader(models, *collision, model, dormant);
        } else {
            auto starts = viewer::placeZombies(*collision, model, spawn, count, o.zombieRadius);
            zombies = models.place(starts, false, dormant);
        }
        if (zombies.instances.size() != count + dormant)
            throw std::runtime_error("Scenario population does not match the requested zombie count");
        validateSessionZombies(zombies);
        zombies.setPerceptionEnabled(role == SceneRole::Authority && o.zombiePerception);
        for (const auto& prepared : zombies.dismembermentAssets)
            content.insert(content.end(), prepared.resources.begin(), prepared.resources.end());
        for (const auto& prepared : zombies.capsuleAssets)
            content.insert(content.end(), prepared.resources.begin(), prepared.resources.end());
        content.insert(content.end(), models.files().begin(), models.files().end());
    }
    std::vector<std::filesystem::path> definitions;
    for (const auto* directory : {"storage/weapons", "storage/ammo", "storage/medical", "storage/items"})
        for (const auto& entry : std::filesystem::directory_iterator(resourceRoot() / directory)) {
            const auto filename = entry.path().filename().string();
            const bool tags = filename.size() >= 9 && filename.compare(filename.size() - 9, 9, ".tags.txt") == 0;
            if (entry.is_regular_file() && (entry.path().extension() == ".toml" || tags))
                definitions.push_back(entry.path());
        }
    std::sort(definitions.begin(), definitions.end());
    content.insert(content.end(), definitions.begin(), definitions.end());
    for (const auto& file : viewer::acousticConfigFiles(resourceRoot() / "storage"))
        if (std::find(content.begin(), content.end(), file) == content.end()) content.push_back(file);
    if (campaignMode) {
        content.push_back(campaignConfigPath());
        const auto images = campaignConfig().densityImages();
        content.insert(content.end(), images.begin(), images.end());
    }
    content.push_back(resourceRoot() / "inventory.toml");
    content.push_back(resourceRoot() / "doors.toml");
    content.push_back(resourceRoot() / "skills.toml");
    // Kick contacts use the same leg poses as the clients.
    content.push_back(resourceRoot() / "assets/player/locomotion.json");
    for (const auto& skill : viewer::loadMeleeSkills(resourceRoot()))
        content.push_back(resourceRoot() / "skills/melee" / (skill.id + ".skill.toml"));
    for (const char* file : {"equipment.toml", "backpacks.toml", "loadout.toml"})
        content.push_back(resourceRoot() / "storage" / file);
    const auto vehicleFiles = viewer::vehicleConfigFiles(resourceRoot() / "vehicles");
    content.insert(content.end(), vehicleFiles.begin(), vehicleFiles.end());
    if (o.dogCount > viewer::maxDogs) throw std::runtime_error("Dog population exceeds multiplayer capacity");
    if (o.dogCount) {
        dogs = role == SceneRole::Replica ? viewer::loadDogLayer(o.dogAssets,
            std::vector<glm::mat4>(o.dogCount,glm::mat4(1)),true) :
            dogPopulationLoader ? dogPopulationLoader(o.dogAssets,*collision,model) :
            viewer::loadDogLayer(o.dogAssets,*collision,model,spawn,o.dogCount,o.zombieRadius);
        if (dogs.instances.size() != o.dogCount) throw std::runtime_error("Scenario does not match the requested dog count");
        if (role == SceneRole::Authority) dogs.setPhysicsWorld(physics);
        if (role == SceneRole::Authority)
            viewer::configureDogHunting(dogs,mapSource,floorplans->footprints(),
                zombies.navigation() ? zombies.navigation()->sharedMesh() : nullptr);
        const auto paths = viewer::dogAssetPaths(o.dogAssets);
        content.insert(content.end(),paths.begin(),paths.end());
    }
    for (const auto& path : content) {
        auto extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (extension == ".glb" || extension == ".gltf") validateSessionGlb(path);
    }
    if (o.birds) content.push_back(resourceRoot() / "assets/pigeon/flock.json");
    fingerprint = sceneFingerprint(o, zombies.instances.size(), spawnEye, content, generatedGeometryFingerprint, &mapSource);
    zombieCollisions = std::make_unique<viewer::ZombiePlayerCollision>(zombies, role == SceneRole::Replica);
    collision->setCharacterContacts(zombieCollisions->source());
    std::cout << "Scene ready: " << zombies.instances.size() << " zombies, " << dogs.instances.size() << " dogs, fingerprint " << fingerprint << '\n';
}
} // namespace multiplayer
