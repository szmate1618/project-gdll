#pragma once
#include "protocol.hpp"
#include "resources.hpp"
#include "map_source.hpp"
#include "box_layer.hpp"
#include "ground_items.hpp"
#include "collision_world.hpp"
#include "crop_layer.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "interior_zombies.hpp"
#include "forest_layer.hpp"
#include "physics_world.hpp"
#include "tree_layer.hpp"
#include "undergrowth.hpp"
#include "zombie_layer.hpp"
#include "zombie_player_collision.hpp"
#include "zombie_scenario_config.hpp"
#include "race_scenario_config.hpp"
#include "weapons.hpp"
#include "inventory/player_inventory.hpp"
#include "vegetation_selection.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_placement.hpp"
#include "day_night.hpp"
#include "rain_effects.hpp"
#include "weather.hpp"
#include "settings.hpp"
#include "replay/options.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace viewer { class ZombieModelLoad; }
namespace multiplayer {
class ScenePreload;
struct Options {
    std::filesystem::path map = "output/godollo.glb";
    std::string sessionLevel; // Portable content-root map key negotiated before loading.
    bool raceMode = false;
    bool arenaMode = false;
    bool campaignMode = false;
    std::vector<glm::vec2> raceCheckpoints; // Host-provided map marker centers for the client HUD.
    std::optional<ProceduralRaceDescriptor> proceduralRace{};
    // Received once during discovery. Replicas reconstruct from these samples;
    // only the authority evaluates the procedural terrain function.
    std::optional<viewer::ProceduralRaceData> proceduralRaceData{};
    std::filesystem::path zombieAssets = resourceRoot() / "assets/zombies/models";
    std::string address = "127.0.0.1:27020";
    std::uint16_t port = 27020;
    std::optional<glm::vec2> spawn;
    viewer::VegetationSelection vegetation;
    std::filesystem::path dogAssets = resourceRoot() / "assets/undead_dog/models";
    std::size_t dogCount = 0;
    std::size_t zombieCount = 100;
    // Negotiated effective slots, including authored populations on small maps.
    // Used only by replicas; it never triggers population generation/navigation.
    std::optional<std::size_t> replicaZombieCount;
    float zombieRadius = 100;
    bool trees = true, forests = true, headless = false, hidden = false, bot = false;
    bool cars = true;
    bool collideTerrainOverlays = false; // Headless experiment control; fitted overlays normally use terrain.
    bool audio = true;
    viewer::replay::Options replay; // Presentation only, never sent to the server.
    bool indoorWallOcclusion = true; // Local camera visibility.
    bool sceneryOcclusion = false, scalarScenery = false;
    bool terrainHorizon = true, sunReceiverCulling = true; // Local outdoor rendering.
    viewer::WeatherOptions weather;
    viewer::RainEffects rainEffects;
    bool lightning = true; // Storms in changing weather only.
    bool streetlights = true; // Local night visuals only.
    viewer::GraphicsSettings graphics; // Local preferences, never negotiated with the host.
    std::optional<viewer::OpenGLVersion> openGLOverride; // This launch only.
    viewer::AudioSettings audioSettings;
    std::filesystem::path settingsFile; // Empty for headless clients and isolated tests.
    bool birds = false; // Server opt-in during the deterministic flock experiment.
    bool zombiePerception = true; // Authoritative server setting; not world identity.
    bool explicitLook = false;
    glm::vec2 look{-90, 0}; // Client yaw/pitch in degrees; independent of world identity.
    viewer::DayNightCycle dayNight;
    double seconds = 0;
    float fakeLagMs = 0, fakeLossPercent = 0;
    std::filesystem::path screenshot;
};
Options parseOptions(int argc, char** argv, bool server,
    const std::optional<viewer::Settings>& settingsDefaults = {});
void applySettingsDefaults(Options& options, const viewer::Settings& settings);
// Count includes dormant slots, after checking the map extent.
std::string sceneFingerprint(const Options& options, std::size_t count, glm::vec3 spawnEye,
                             const std::vector<std::filesystem::path>& content,
                             const std::string& generatedGeometryFingerprint = {},
                             const viewer::MapSource* map = nullptr,
                             std::vector<std::string>* legacyCampaignFingerprints = nullptr);
using ZombiePopulationLoader = std::function<viewer::ZombieLayer(
    viewer::ZombieModelLoad&, const viewer::CollisionWorld&, const viewer::Model&, std::size_t dormant)>;
using DogPopulationLoader = std::function<viewer::DogLayer(
    const std::filesystem::path&, const viewer::CollisionWorld&, const viewer::Model&)>;
enum class SceneRole { Authority, Replica };
// Clients load shared assets and hidden stable-ID slots, without generating
// authoritative placements, spatial indexes or navigation routes.
struct Scene {
    explicit Scene(const Options& options, const ZombiePopulationLoader& populationLoader = {},
                   const std::optional<viewer::ZombieScenarioConfig::Player>& player = std::nullopt,
                   SceneRole role = SceneRole::Authority, const DogPopulationLoader& dogPopulationLoader = {},
                   const std::optional<viewer::RaceScenarioConfig>& raceConfig = std::nullopt,
                   ScenePreload* preload = nullptr);
    viewer::MapSource mapSource;
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    std::unique_ptr<viewer::DoorLayer> doors;
    std::unique_ptr<viewer::BoxLayer> boxes;
    std::unique_ptr<viewer::GroundItems> groundItems;
    viewer::PaintLayer paint;
    std::array<viewer::Model, viewer::weaponIds.size()> groundModels;
    std::unique_ptr<viewer::Grenades> grenades;

    std::unique_ptr<viewer::VehicleLayer> vehicles;
    std::optional<std::vector<viewer::VehiclePlacement>> vehiclePlacements;
    std::optional<viewer::RaceScenarioConfig> race; // Authority owns rules/grid; replicas receive poses and progress.
    bool arenaMode = false;
    bool campaignMode = false;
    std::optional<viewer::ProceduralRaceData> proceduralRaceData; // Canonical level published to joining clients.
    std::optional<viewer::TreeLayer> trees;
    std::optional<viewer::ForestLayer> forests;
    std::optional<viewer::CropLayout> crops; // Graphical replica, consumed at upload.
    viewer::UndergrowthIndex undergrowth;
    std::unique_ptr<viewer::CollisionWorld> collision;
    std::unique_ptr<viewer::FloorplanLayer> floorplans;
    std::unique_ptr<viewer::InteriorZombies> interiorZombies; // Authority only; shared reserved tail.
    viewer::ZombieLayer zombies;
    std::unique_ptr<viewer::ZombiePlayerCollision> zombieCollisions;
    viewer::DogLayer dogs;
    glm::vec3 spawnEye{0};
    glm::vec2 spawnOrientation{-90, 0};

    viewer::DayNightCycle dayNight;
    bool birdsEnabled = false;
    std::string fingerprint;
    std::vector<std::string> legacyCampaignFingerprints; // Host saves only, never accepted for joining a session.
    const viewer::Weapons initialWeapons;
    const viewer::PlayerInventory initialInventory;
};
} // namespace multiplayer
