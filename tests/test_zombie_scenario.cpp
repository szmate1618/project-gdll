#include "zombie_scenario.hpp"
#include "zombie_navigation.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

viewer::Model terrain() {
    viewer::Model model;
    viewer::Primitive primitive;
    for (const auto p : {glm::vec3(-100,5,-100), glm::vec3(-100,5,100),
                         glm::vec3(100,5,100), glm::vec3(100,5,-100)}) {
        viewer::Vertex vertex;
        vertex.position = p;
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0,1,2,0,2,3};
    model.primitives.push_back(std::move(primitive));
    model.draws.push_back({0, glm::mat4(1), "terrain"});
    model.boundsMin = {-100,5,-100};
    model.boundsMax = {100,5,100};
    return model;
}

viewer::navmesh_path::Mesh mesh() {
    using namespace viewer::navmesh_path;
    return Mesh({{-90,-90},{90,-90},{90,90},{-90,90}},
                std::vector<Triangle>{{{0,1,2},{noTriangle,noTriangle,1}},
                                      {{0,2,3},{0,noTriangle,noTriangle}}});
}

viewer::ZombieScenarioConfig config(std::size_t count = 1000) {
    viewer::ZombieScenarioConfig result;
    result.hordes.emplace_back();
    result.hordes.front().name = "test_horde";
    result.hordes.front().count = count;
    result.hordes.front().movement = viewer::ZombieScenarioMovement::travel;
    result.seed = 42;
    result.hordes.front().spawn = {{-60,-60,60,60}};
    return result;
}

void spawnClearance() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    auto settings = config(1);
    auto& group = settings.hordes.front();
    group.spawn = {{-1,-1,1,1}};
    group.destination = {{39,39,41,41}};
    group.placementSearchRadius = 0;
    const viewer::ZombieSpawnExclusion area{{40,40},5,{{-40,-40},{0,0}}};
    // A passing column may start by a house and travel into the checkpoint.
    const auto walkers = viewer::generateZombieScenario(world,scene,mesh(),settings,1,area);
    require(walkers.destinations.front().has_value(),"Spawn clearance blocked a valid traveling group");
    const auto blocked = [&] {
        try { (void)viewer::generateZombieScenario(world,scene,mesh(),settings,1,area); }
        catch (const std::runtime_error& error) {
            return std::string(error.what()).find("spawn exclusion") != std::string::npos;
        }
        return false;
    };
    group.spawn = {{39,39,41,41}};
    group.destination = {{-1,-1,1,1}};
    require(blocked(),"Travelers spawned inside checkpoint clearance");
    group.movement = viewer::ZombieScenarioMovement::idle;
    group.destination.reset();
    group.spawn = {{-1,-1,1,1}};
    require(blocked(),"Stationary group spawned beside a reserved house");
}

struct Files {
    std::filesystem::path directory = std::filesystem::temp_directory_path() /
        ("zombie-scenario-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Files() { std::filesystem::create_directories(directory); }
    ~Files() { std::error_code ignored; std::filesystem::remove_all(directory, ignored); }

    static void integer(std::vector<unsigned char>& bytes, std::size_t offset, std::uint64_t value, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes[offset + i] = static_cast<unsigned char>(value >> (8 * i));
    }
    static void real(std::vector<unsigned char>& bytes, std::size_t offset, double value) {
        std::uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        integer(bytes, offset, bits, 8);
    }
    std::filesystem::path navmesh() const {
        using namespace viewer::navmesh_path;
        std::vector<unsigned char> bytes(128 + 64 + 48);
        std::memcpy(bytes.data(), "GDNAV01\0", 8);
        integer(bytes, 8, 4, 4); integer(bytes, 12, 2, 4);
        real(bytes, 16, -90); real(bytes, 24, -90); real(bytes, 32, 90); real(bytes, 40, 90);
        real(bytes, 48, .3); real(bytes, 56, .002); real(bytes, 64, .05); real(bytes, 72, .005);
        integer(bytes, 80, 64, 8); integer(bytes, 88, 48, 8);
        const double coordinates[]{-90,-90,90,-90,90,90,-90,90};
        for (unsigned i = 0; i < 8; ++i) real(bytes, 128 + 8 * i, coordinates[i]);
        const std::uint32_t records[]{0,1,2,noTriangle,noTriangle,1,0,2,3,0,noTriangle,noTriangle};
        for (unsigned i = 0; i < 12; ++i) integer(bytes, 192 + 4 * i, records[i], 4);
        const auto path = directory / "map.navmesh";
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        require(file.good(), "Cannot write scenario navmesh fixture");
        return path;
    }
    std::filesystem::path asset() const {
        // One animated triangle supplies a real loader input without external assets.
        const float values[]{-.2f,0,0, .2f,0,0, 0,1.8f,0, 0,1, 0,0,0, 0,0,0};
        std::vector<unsigned char> bytes(sizeof(values));
        for (std::size_t i = 0; i < sizeof(values) / sizeof(float); ++i) {
            std::uint32_t bits;
            std::memcpy(&bits, &values[i], 4);
            integer(bytes, 4 * i, bits, 4);
        }
        std::ofstream binary(directory / "character.bin", std::ios::binary);
        binary.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        binary.close();
        const auto path = directory / "character.gltf";
        std::ofstream file(path);
        file << R"({
  "asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
  "nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
  "buffers":[{"uri":"character.bin","byteLength":68}],
  "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},
                 {"buffer":0,"byteOffset":36,"byteLength":8},
                 {"buffer":0,"byteOffset":44,"byteLength":24}],
  "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
               {"bufferView":1,"componentType":5126,"count":2,"type":"SCALAR"},
               {"bufferView":2,"componentType":5126,"count":2,"type":"VEC3"}],
  "animations":[{"name":"Idle","samplers":[{"input":1,"output":2}],
                 "channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]
})";
        require(binary.good() && file.good(), "Cannot write scenario character fixture");
        return path;
    }
};

void idlePopulationNeedsOnlyGround() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const Files files;
    const auto path = files.directory / "idle.toml";
    std::ofstream(path) << R"(seed = 42
[zombies.defaulted]
count = 24
spawn = [92, -60, 98, 60]
[zombies.explicit]
movement = "idle"
count = 24
spawn = [-98, -60, -92, 60]
[zombies.mapwide]
movement = "idle"
count = 16
)";
    const auto settings = viewer::loadZombieScenarioConfig(path);
    require(!settings.needsNavigation(), "Default and explicit idle hordes must not require navigation");
    const auto population = viewer::generateZombieScenario(world, scene, nullptr, settings);
    const auto repeated = viewer::generateZombieScenario(world, scene, nullptr, settings);
    require(population.placements.size() == 64 && population.destinations.size() == 64 &&
            population.placements == repeated.placements,
            "Idle-only placement must preserve counts and seeded repeatability without a mesh");
    std::size_t id = 0;
    for (const auto& horde : settings.hordes) {
        for (std::size_t member = 0; member < horde.count; ++member, ++id) {
            const glm::vec3 feet(population.placements[id][3]);
            require(feet.y == 5 && std::abs(feet.x) <= 100 && std::abs(feet.z) <= 100 &&
                    !population.destinations[id], "Idle actors must stand on rendered ground without destinations");
            if (horde.spawn)
                require(feet.x >= (*horde.spawn)[0] && feet.z >= (*horde.spawn)[1] &&
                        feet.x <= (*horde.spawn)[2] && feet.z <= (*horde.spawn)[3],
                        "Idle placement escaped its authored world rectangle");
            for (std::size_t other = 0; other < id; ++other) {
                const glm::vec3 previous(population.placements[other][3]);
                require(glm::length(glm::vec2(feet.x - previous.x, feet.z - previous.z)) >= .6f,
                        "Idle bodies from separate groups must not overlap");
            }
        }
    }
    const auto missingMesh = files.directory / "does-not-exist.navmesh";
    require(!std::filesystem::exists(missingMesh), "Idle loader fixture must not supply a navigation cache");
    auto layer = viewer::loadZombieScenario(files.asset(), world, scene, missingMesh, settings);
    require(layer.instances.size() == 64 && !layer.navigation(),
            "Idle cold loading must succeed without opening or initializing navigation");
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    layer.setPerceptionEnabled(false);
    for (int step = 0; step < 10; ++step) {
        clock.advance(.1);
        layer.updateBehaviorForPlayers(.1f, {}, world, clock.seconds());
    }
    layer.setPerceptionEnabled(true);
    for (int step = 0; step < 10; ++step) {
        clock.advance(.1);
        layer.updateBehavior(.1f, viewer::ZombiePlayer{{10000, 5, 10000}}, world, clock.seconds());
    }
    for (std::size_t actor = 0; actor < layer.instances.size(); ++actor)
        require(layer.instances[actor].restRoot == population.placements[actor] &&
                !layer.instances[actor].walking && !layer.scenarioDestination(actor),
                "Idle scenarios must remain still without a nearby player or autonomous route");
    layer.setPerceptionStaggering(false);
    const auto& actor = layer.instances.front();
    const auto player = glm::vec3(actor.restRoot[3]) + glm::vec3(actor.restRoot[2]) * 10.f;
    clock.advance(.1);
    layer.updateBehavior(.1f, viewer::ZombiePlayer{player}, world, clock.seconds());
    require(layer.behaviors.find(0) && layer.behaviors.find(0)->state == viewer::ZombieState::chasing &&
            layer.behaviors.find(0)->target == player && !layer.navigation(),
            "Normal perception must wake an idle scenario actor without requesting navigation");
    clock.reset();
}

void mixedMovementPlansOnlyTravelers() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const auto navmesh = mesh();
    auto settings = config(12);
    settings.hordes.front().name = "idle_east";
    settings.hordes.front().movement = viewer::ZombieScenarioMovement::idle;
    settings.hordes.front().spawn = {{92, -60, 98, 60}}; // Valid ground entirely beyond the mesh.
    auto travelers = config(8).hordes.front();
    travelers.name = "travel";
    settings.hordes.push_back(travelers);
    auto idleWest = settings.hordes.front();
    idleWest.name = "idle_west";
    idleWest.count = 5;
    idleWest.spawn = {{-98, -60, -92, 60}};
    settings.hordes.push_back(idleWest);
    require(settings.needsNavigation(), "Any travelling group must require a navigation cache");
    const auto population = viewer::generateZombieScenario(world, scene, &navmesh, settings);
    const Files files;
    auto layer = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings);
    require(layer.instances.size() == 25 && layer.navigation() &&
            layer.navigation()->stats().requests == 8 && layer.navigation()->stats().foundPaths == 8,
            "A mixed scenario must preplan exactly its travelling members before simulation");
    auto reserved = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings, 3);
    require(reserved.instances.size() == 28 && reserved.navigation()->capacity() == 28 &&
            reserved.navigation()->stats().requests == 8,
            "Scenario cold load must reserve dormant capacity without planning extra routes");
    for (std::size_t id = 25; id < 28; ++id)
        require(reserved.instances[id].removed && !reserved.scenarioDestination(id) && !reserved.navigation()->pathFor(id),
                "Reserved actors must start hidden and have no scenario destinations");
    const auto destination = *reserved.scenarioDestination(12);
    reserved.activateInteriorZombie(25, glm::translate(glm::mat4(1), {50, 0, 50}));
    reserved.setInteriorSleeping(25, true); reserved.setInteriorSleeping(25, false);
    require(reserved.instances.size() == 28 && *reserved.scenarioDestination(12) == destination &&
            reserved.navigation()->pathFor(12) && reserved.navigation()->stats().requests == 8,
            "Activating and sleeping an interior slot must preserve existing travel routes");
    const auto replica = viewer::loadZombieLayer(files.asset(), std::vector<glm::mat4>(28, glm::mat4(1)), true);
    require(replica.instances.size() == 28 && std::all_of(replica.instances.begin(), replica.instances.end(),
            [](const auto& z) { return z.removed; }), "Replica must load the negotiated total once, initially hidden");
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        const bool travelling = id >= 12 && id < 20;
        require(bool(population.destinations[id]) == travelling && bool(layer.scenarioDestination(id)) == travelling,
                "Idle members must leave holes in the stable-ID route table");
        if (travelling)
            require(*layer.scenarioDestination(id) == population.destinations[id].value(),
                    "Mixed cold loading changed a travel destination");
        else {
            const glm::vec3 feet(layer.instances[id].restRoot[3]);
            require(navmesh.locate({feet.x, feet.z}) == viewer::navmesh_path::noPolygon &&
                    !layer.navigation()->pathFor(id), "Idle spawns outside navigation coverage must remain valid and unplanned");
        }
    }
    layer.setPerceptionEnabled(false);
    bool moved = false;
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    for (int step = 0; step < 10; ++step) {
        clock.advance(.1);
        layer.updateBehaviorForPlayers(.1f, {}, world, clock.seconds());
    }
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        if (id >= 12 && id < 20) moved |= layer.instances[id].restRoot != population.placements[id];
        else require(layer.instances[id].restRoot == population.placements[id] && !layer.instances[id].walking,
                     "Autonomous travel must not move idle groups sharing the population");
    }
    require(moved && layer.navigation()->stats().requests == 8,
            "Mixed autonomous movement must reuse only the cold-planned travel routes");
    bool rejected = false;
    try { (void)viewer::loadZombieScenario(files.asset(), world, scene, files.directory / "missing.navmesh", config(1)); }
    catch (const std::exception&) { rejected = true; }
    require(rejected, "A travelling scenario must still reject a missing navigation cache");
    clock.reset();
}

void randomPopulationAndColdLoad() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene, {{{0,0,0}, 4, 15}});
    const auto navmesh = mesh();
    auto settings = config();
    const auto first = viewer::generateZombieScenario(world, scene, navmesh, settings);
    const auto repeated = viewer::generateZombieScenario(world, scene, navmesh, settings);
    require(first.placements.size() == 1000 && first.destinations.size() == 1000, "Scenario silently reduced its population");
    std::size_t outsideSpawn = 0;
    for (std::size_t i = 0; i < first.placements.size(); ++i) {
        require(first.placements[i] == repeated.placements[i] && first.destinations[i] == repeated.destinations[i],
                "A seeded scenario is not repeatable");
        const glm::vec3 p(first.placements[i][3]), target(first.destinations[i].value());
        require(p.y == 5 && target.y == 5, "Scenario endpoints do not follow the rendered ground");
        require(std::abs(p.x) <= 60 && std::abs(p.z) <= 60, "Spawn escaped its rectangle");
        require(glm::length(glm::vec2(p.x,p.z)) > 4.29f && glm::length(glm::vec2(target.x,target.z)) > 4.29f,
                "Scenario endpoint overlaps a tree trunk");
        require(navmesh.locate({target.x,target.z}) != viewer::navmesh_path::noPolygon,
                "Scenario target is outside the navmesh");
        if (std::abs(target.x) > 60 || std::abs(target.z) > 60) ++outsideSpawn;
        for (std::size_t j = 0; j < i; ++j)
            require(glm::length(glm::vec2(p.x - first.placements[j][3].x, p.z - first.placements[j][3].z)) >= .6f,
                    "Random spawn bodies overlap");
    }
    require(outsideSpawn > 200, "Random destinations were confined to the spawn rectangle");
    settings.seed = 43;
    require(viewer::generateZombieScenario(world, scene, navmesh, settings).placements[0] != first.placements[0],
            "The scenario seed does not affect placement");
    settings.seed = 42;
    const Files files;
    auto layer = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings);
    require(layer.instances.size() == 1000 && layer.navigation(), "Cold scenario load did not create the population and navigation");
    require(layer.navigation()->stats().foundPaths == 1000 && layer.navigation()->stats().requests == 1000,
            "Scenario paths were deferred until the first simulation step");
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        require(layer.navigation()->pathFor(id) != 0 && layer.scenarioDestination(id), "A loaded scenario zombie has no route");
        require(*layer.scenarioDestination(id) == first.destinations[id].value(), "Cold loader changed seeded destination selection");
    }
}

void multipleHordesAndOptionalRegions() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const auto navmesh = mesh();
    const Files files;
    const auto path = files.directory / "scenario.toml";
    std::ofstream(path) << R"(seed = 42
[zombies.crossing]
movement = "travel"
count = 80
spawn = [-80, -70, -40, -20]
destination = [40, 20, 80, 70]
[zombies.destination_only]
movement = "travel"
count = 80
destination = [-80, 20, -40, 70]
[zombies.mapwide]
movement = "travel"
count = 80
[zombies.spawn_only]
movement = "travel"
count = 80
spawn = [-80, -70, -40, -20]
)";
    const auto settings = viewer::loadZombieScenarioConfig(path);
    const auto population = viewer::generateZombieScenario(world, scene, navmesh, settings);
    require(population.placements.size() == 320 && population.destinations.size() == 320,
            "Named horde populations were not combined");
    std::size_t id = 0, unrestrictedSpawns = 0, unrestrictedDestinations = 0;
    for (const auto& horde : settings.hordes) {
        for (std::size_t member = 0; member < horde.count; ++member, ++id) {
            const auto p = glm::vec3(population.placements[id][3]);
            const auto goal = population.destinations[id].value();
            if (horde.spawn)
                require(p.x >= -80 && p.x <= -40 && p.z >= -70 && p.z <= -20,
                        "Horde spawn escaped its asymmetric world X/Z rectangle");
            else if (p.x > 0) ++unrestrictedSpawns;
            if (horde.name == "crossing")
                require(goal.x >= 40 && goal.x <= 80 && goal.z >= 20 && goal.z <= 70,
                        "Horde destination escaped its independent rectangle");
            else if (horde.name == "destination_only")
                require(goal.x >= -80 && goal.x <= -40 && goal.z >= 20 && goal.z <= 70,
                        "Destination-only bounds were ignored");
            else if (goal.x > 0) ++unrestrictedDestinations;
            for (std::size_t other = 0; other < id; ++other) {
                const auto q = glm::vec3(population.placements[other][3]);
                require(glm::length(glm::vec2(p.x - q.x, p.z - q.z)) >= .6f,
                        "Bodies from separate hordes overlap");
            }
        }
    }
    require(unrestrictedSpawns > 20 && unrestrictedDestinations > 20,
            "Omitted rectangles did not allow positions across the map");
    const auto layer = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings);
    require(layer.instances.size() == 320 && layer.navigation()->stats().foundPaths == 320,
            "Cold loader did not preplan every named horde");
    for (std::size_t member = 0; member < 320; ++member)
        require(*layer.scenarioDestination(member) == population.destinations[member].value(),
                "Cold loading changed a named horde's seeded destinations");
}

void worldRegionsIgnoreGeographicMetadata() {
    auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    auto settings = config(40);
    auto& horde = settings.hordes.front();
    horde.spawn = {{-80,20,-40,70}};
    horde.destination = {{40,-70,80,-20}};
    const auto unreferenced = viewer::generateZombieScenario(world, scene, mesh(), settings);
    scene.geographicFrame = viewer::Model::GeographicFrame{"EPSG:32634", {375000, 5273000}};
    const auto population = viewer::generateZombieScenario(world, scene, mesh(), settings);
    for (std::size_t id = 0; id < horde.count; ++id) {
        const auto p = glm::vec3(population.placements[id][3]);
        const auto goal = population.destinations[id].value();
        require(p.x >= -80 && p.x <= -40 && p.z >= 20 && p.z <= 70 &&
                    goal.x >= 40 && goal.x <= 80 && goal.z >= -70 && goal.z <= -20,
                "World endpoint rectangles must preserve east/south meter axes");
        require(population.placements[id] == unreferenced.placements[id] &&
                    population.destinations[id] == unreferenced.destinations[id],
                "Map geographic metadata must not change world scenario locations");
    }
}

void namedGroupLayouts() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const auto navigation = mesh();
    const Files files;
    const auto path = files.directory / "groups.toml";
    std::ofstream(path) << R"(version = 8
seed = 0
[zombies.gardens]
count = 2
extra_per_survivor = 4
cap = 9
spawn = [-80,-60,-40,-20]
[zombies.patrol]
count = 6
extra_per_survivor = 2
cap = 10
movement = "travel"
spawn = [20,10,50,40]
destination = [-5,-5,5,5]
)";
    auto settings = viewer::loadZombieScenarioConfig(path);
    const auto solo = viewer::generateZombieScenario(world, scene, navigation, settings);
    const auto team = viewer::generateZombieScenario(world, scene, navigation, settings, 3);
    require(solo.placements.size() == 8 && team.placements.size() == 19,
            "Deployment did not resolve each horde's active count");
    const auto layer = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings);
    require(layer.instances.size() == 8 && !layer.scenarioDestination(0),
            "Standalone cold load must use solo sizes and leave idle members without routes");
    for (std::size_t i = 0; i < 6; ++i) {
        require(solo.placements[2+i] == team.placements[9+i] && solo.destinations[2+i] == team.destinations[9+i],
                "Growing a disjoint group shifted a named patrol's random stream");
        require(layer.scenarioDestination(2+i) && *layer.scenarioDestination(2+i) == *solo.destinations[2+i],
                "Standalone cold load lost a named route");
    }
    settings.hordes.erase(settings.hordes.begin());
    const auto alone = viewer::generateZombieScenario(world, scene, navigation, settings);
    require(alone.placements.front() == solo.placements[2] && alone.destinations.front() == solo.destinations[2],
            "Removing another group changed this group's seed");
    settings.hordes.front().name = "renamed";
    require(viewer::generateZombieScenario(world, scene, navigation, settings).placements != alone.placements,
            "A group name must contribute to its layout");
    settings.hordes.front().name = "patrol";
    settings.seed = 1;
    require(viewer::generateZombieScenario(world, scene, navigation, settings).placements != alone.placements,
            "The base seed must contribute to each group layout");
}

void distinctTravelEndpoints() {
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const auto navigation = mesh();
    auto settings = config(1);
    auto& first = settings.hordes.front();
    first.destination = {{60,60,60.05,60.05}};
    first.placementSearchRadius = 0;
    auto second = first;
    second.name = "second";
    settings.hordes.push_back(second);
    // Both goals lie on navigable ground, but there is only room for one body.
    for (int version = 4; version <= 7; ++version) {
        settings.version = version;
        const auto legacy = viewer::generateZombieScenario(world, scene, navigation, settings);
        require(legacy.destinations.size() == 2 && glm::distance(*legacy.destinations[0], *legacy.destinations[1]) < .1f,
                "Legacy layouts must continue to allow closely packed endpoints");
        const auto start = glm::vec3(legacy.placements[0][3]);
        require(std::abs(start.x + 15.05519f) < .0001f && std::abs(start.z - 35.58516f) < .0001f,
                "Legacy seeded placement sequence changed");
    }
    settings.version = 8;
    bool rejected = false;
    try { (void)viewer::generateZombieScenario(world, scene, navigation, settings); }
    catch (const std::runtime_error& error) {
        const std::string message(error.what());
        rejected = message.find("destination region") != std::string::npos && message.find("second") != std::string::npos;
    }
    require(rejected, "A second group was allowed to reuse a reserved endpoint");
    for (auto& horde : settings.hordes) {
        horde.count = 15;
        horde.destination = {{50,50,56,56}};
        horde.placementSearchRadius = 3;
    }
    const auto spread = viewer::generateZombieScenario(world, scene, navigation, settings);
    require(spread.destinations.size() == 30, "Destination repair reduced the population");
    for (std::size_t i = 0; i < spread.destinations.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
            require(glm::distance(*spread.destinations[i], *spread.destinations[j]) >= .602f,
                    "Travel goals overlap within or between groups");
}

void orderedPlacement() {
    const Files files;
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    const auto path = files.directory / "patrol.toml";
    std::ofstream(path) << R"(version = 9
seed = 42
[zombies.guards]
count = 2
spawn = [-80, -80, -60, -60]
[zombies.walkers]
count = 4
extra_per_survivor = 2
cap = 8
movement = "travel"
spawn = [0,0,6,6]
destinations = [[10,10,16,16], [20,10,26,16], [0,0,6,6]]
route_mode = "circular"
)";
    const auto settings = viewer::loadZombieScenarioConfig(path);
    const auto solo = viewer::generateZombieScenario(world, scene, mesh(), settings);
    const auto team = viewer::generateZombieScenario(world, scene, mesh(), settings, 3);
    require(solo.continuations.size() == 4 && team.continuations.size() == 8,
            "Only travelers at the deployed team size need extended routes");
    std::vector<glm::vec3> reserved;
    for (std::size_t i = 0; i < team.continuations.size(); ++i) {
        const auto& route = team.continuations[i];
        const auto id = i + 2;
        require(route.id == id && route.mode == viewer::ZombieRouteMode::circular && route.remaining.size() == 2,
                "Mixed placement lost travel IDs or sampled a new point for spawn");
        const auto first = team.destinations[id].value();
        require(first.x >= 10 && first.x <= 16 && route.remaining[0].x >= 20 && route.remaining[0].x <= 26 &&
                route.remaining[1].x >= 0 && route.remaining[1].x <= 6, "Stops left their ordered rectangles");
        for (auto feet : {glm::vec3(team.placements[id][3]), first, route.remaining[0], route.remaining[1]}) {
            require(feet.y == 5, "A stop left rendered ground");
            for (auto other : reserved) require(glm::distance(feet,other) >= .602f, "Return stops overlap");
            reserved.push_back(feet);
        }
        if (i < solo.continuations.size())
            require(solo.placements[id] == team.placements[id] && solo.destinations[id] == first &&
                    solo.continuations[i].remaining == route.remaining, "Retry changed a seeded route");
    }
    const auto layer = viewer::loadZombieScenario(files.asset(), world, scene, files.navmesh(), settings, 3);
    require(layer.navigation()->stats().requests == 16 && !layer.scenarioDestination(0) &&
            !layer.scenarioDestination(6) && *layer.scenarioDestination(2) == *solo.destinations[2],
            "Cold load did not preplan all circular legs exclusively for active travelers");
}

void disconnectedDestinationsAndBoundedFailure() {
    using namespace viewer::navmesh_path;
    const auto scene = terrain();
    const viewer::CollisionWorld world(scene);
    for (const auto count : {std::size_t(0), viewer::zombieScenarioMaximumCount + 1}) {
        try { (void)viewer::generateZombieScenario(world, scene, mesh(), config(count)); }
        catch (const std::invalid_argument&) { continue; }
        throw std::runtime_error("An unbounded direct scenario population was accepted");
    }
    Mesh islands({{-90,-90},{-2,-90},{-2,90},{-90,90},{2,-90},{90,-90},{90,90},{2,90}},
                 {{0,4},{4,4}}, {{0,noPolygon},{1,noPolygon},{2,noPolygon},{3,noPolygon},
                                 {4,noPolygon},{5,noPolygon},{6,noPolygon},{7,noPolygon}});
    auto settings = config(30);
    settings.hordes.front().spawn = viewer::ZombieHordeConfig::Rectangle{-60,-60,-20,60};
    const auto population = viewer::generateZombieScenario(world, scene, islands, settings);
    for (const auto& target : population.destinations)
        require(target.value().x <= -2, "A scenario zombie received a destination on another island");
    settings = config(100);
    settings.hordes.front().spawn.reset();
    const auto mapwide = viewer::generateZombieScenario(world, scene, islands, settings);
    std::size_t left = 0, right = 0;
    for (std::size_t id = 0; id < mapwide.placements.size(); ++id) {
        const auto p = glm::vec3(mapwide.placements[id][3]);
        const auto goal = mapwide.destinations[id].value();
        const auto startPolygon = islands.locate({p.x, p.z});
        const auto goalPolygon = islands.locate({goal.x, goal.z});
        require(startPolygon != noPolygon && goalPolygon != noPolygon &&
                    islands.component(startPolygon) == islands.component(goalPolygon),
                "Mapwide spawning assigned a disconnected destination");
        if (p.x < 0) ++left; else ++right;
    }
    require(left > 20 && right > 20, "Unbounded spawning did not cover all navmesh components");
    settings = config(1);
    settings.hordes.front().spawn = viewer::ZombieHordeConfig::Rectangle{-1,-1,1,1};
    const viewer::CollisionWorld blocked(scene, {{{0,0,0}, 4, 15}});
    const auto fails = [&](const viewer::CollisionWorld& collision, const viewer::ZombieScenarioConfig& input) {
        try { (void)viewer::generateZombieScenario(collision, scene, islands, input); }
        catch (const std::runtime_error& error) {
            require(std::string(error.what()).find("spawn region") != std::string::npos,
                    "Impossible rectangle did not report a useful bounded-placement error");
            return;
        }
        throw std::runtime_error("An impossible scenario rectangle was accepted");
    };
    fails(blocked, settings);
    settings.hordes.front().count = 2;
    settings.hordes.front().spawn = viewer::ZombieHordeConfig::Rectangle{-20.01,-.01,-19.99,.01};
    fails(world, settings); // One safe point fits, but two bodies cannot fit.
    settings = config(1);
    settings.hordes.front().spawn = {{-60,-60,-20,60}};
    const auto destinationFails = [&](const viewer::CollisionWorld& collision) {
        try { (void)viewer::generateZombieScenario(collision, scene, islands, settings); }
        catch (const std::runtime_error& error) {
            const std::string message(error.what());
            require(message.find("destination region") != std::string::npos &&
                        message.find("test_horde") != std::string::npos,
                    "Impossible destinations must identify the failing region and horde");
            return;
        }
        throw std::runtime_error("An impossible destination rectangle was accepted");
    };
    settings.hordes.front().destination = {{20,-60,60,60}};
    destinationFails(world); // Safe ground, but a disconnected island.
    settings.hordes.front().destination = {{-50,-5,-40,5}};
    const viewer::CollisionWorld blockedTarget(scene, {{{-45,0,0}, 15, 40}});
    destinationFails(blockedTarget); // Connected ground entirely blocked by a trunk.
    settings.hordes.front().destination = {{200,200,300,300}};
    destinationFails(world); // Entirely outside the map.
    settings.version = 9;
    settings.hordes.front().destination.reset();
    settings.hordes.front().destinations = {{-50,-5,-40,5},{20,-60,60,60}};
    destinationFails(world); // The second stop is on a disconnected island.
    settings = config(60000);
    settings.hordes.push_back(settings.hordes.front());
    try { (void)viewer::generateZombieScenario(world, scene, islands, settings); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("A direct multi-horde population exceeded the aggregate count limit");
}

viewer::ZombieLayer scripted(const std::vector<glm::vec3>& starts, const std::vector<glm::vec3>& goals) {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back();
    for (const auto start : starts) {
        viewer::ZombieInstance instance;
        instance.transform = instance.restTransform = instance.restRoot = glm::translate(glm::mat4(1), start);
        layer.instances.push_back(instance);
    }
    layer.rebuildSpatialIndex();
    layer.enableNavigation(std::make_unique<viewer::ZombieNavigation>(mesh(), starts.size()));
    layer.setScenarioDestinations(goals);
    return layer;
}

void redeployTravelers() {
    auto layer = scripted({{-40,5,0}, {-40,5,5}, {-40,5,10}}, {{40,5,0}, {40,5,5}, {40,5,10}});
    const auto retire = [&] {
        for (std::size_t id = 0; id < layer.instances.size(); ++id) layer.setInteriorSleeping(id, true);
    };
    retire();
    viewer::ZombieScenarioPopulation retry;
    retry.placements = {glm::translate(glm::mat4(1), {-20,5,0}), glm::translate(glm::mat4(1), {-20,5,5})};
    retry.destinations = {glm::vec3(20,5,0), glm::vec3(200,5,5)}; // Second goal is off the mesh.
    bool failed = false;
    try { viewer::deployZombieScenario(layer, retry); }
    catch (const std::runtime_error&) { failed = true; }
    require(failed, "An unreachable retry was accepted");
    for (std::size_t id = 0; id < layer.instances.size(); ++id)
        require(!layer.scenarioDestination(id) && !layer.navigation()->pathFor(id),
                "Failed deployment retained a partial route or a previous attempt's path");

    retire();
    retry.destinations = {std::nullopt, glm::vec3(20,5,5)};
    viewer::deployZombieScenario(layer, retry);
    require(layer.behaviors.find(0) && !layer.scenarioDestination(0) &&
            layer.scenarioDestination(1) && layer.navigation()->pathFor(1) && layer.instances[2].removed,
            "Retry did not separate the guard, walker and inactive slot");
    retire();
    retry.destinations[0] = glm::vec3(20,5,0);
    retry.continuations = {{1, viewer::ZombieRouteMode::patrol, {{200,5,5}}}};
    failed = false;
    try { viewer::deployZombieScenario(layer, retry, 1); }
    catch (const std::runtime_error& error) {
        failed = std::string(error.what()).find("zombie 2, leg 2") != std::string::npos;
    }
    require(failed && !layer.navigation()->pathUsedBytes() && !layer.scenarioDestination(1) &&
            !layer.scenarioDestination(2), "A failed later leg retained partial routes or lost the campaign offset");
    retire();
    retry.continuations[0].remaining = {{20,5,10}};
    viewer::deployZombieScenario(layer, retry, 1);
    require(!layer.scenarioDestination(0) && layer.scenarioDestination(1) &&
            *layer.scenarioDestination(2) == *retry.destinations[1], "Offset deployment lost a patrol");
}

void routeCycles() {
    using Mode = viewer::ZombieRouteMode;
    const viewer::CollisionWorld world(terrain());
    const glm::vec3 a(0,5,0), b(2,5,0), c(2,5,2), d(0,5,2);
    for (bool distant : {false,true}) for (auto mode : {Mode::once, Mode::patrol, Mode::circular}) {
        auto layer = scripted({a}, {b});
        layer.setDistantScenarioTravelEnabled(distant);
        const auto* nav = layer.navigation();
        const auto before = nav->stats().requests;
        layer.setScenarioRoutes({b}, {{0, mode, {c,d}}});
        const auto handle = nav->pathFor(0);
        const auto searches = before + (mode == Mode::circular ? 4 : 3);
        require(handle && nav->stats().requests == searches &&
                nav->pathUsedBytes() == (mode == Mode::circular ? 5 : 4) * sizeof(viewer::navmesh_path::Point),
                "Patrol duplicated the return path or missed a cold search");
        std::vector<glm::vec3> expected{b,c,d};
        if (mode == Mode::patrol) expected.insert(expected.end(), {c,b,a,b,c,d,c,b,a});
        if (mode == Mode::circular) expected.insert(expected.end(), {a,b,c,d,a,b});
        const auto feet = [&] { return glm::vec3(layer.instances[0].restRoot[3]); };
        for (const auto goal : expected) {
            require(layer.scenarioDestination(0) && *layer.scenarioDestination(0) == goal,
                    "Wrong next goal at a route transition");
            for (int step = 0; step < 135 && !layer.scenarioFinished(0) && *layer.scenarioDestination(0) == goal; ++step) {
                const auto previous = feet();
                layer.updateBehaviorForPlayers(1.f/60, {}, world, 0);
                require(glm::distance(previous,feet()) <= .0201f, "An arrival spent the movement budget twice");
            }
            require(glm::distance(feet(), goal) <= 1e-4f && nav->stats().requests == searches,
                    "Walker skipped a stop, stalled or searched during travel");
            if (!layer.scenarioFinished(0))
                require(nav->pathFor(0) == handle && layer.instances[0].walking, "Intermediate arrival stopped the walker");
        }
        require(layer.scenarioFinished(0) == (mode == Mode::once) &&
                (nav->pathUsedBytes() == 0) == (mode == Mode::once), "Incorrect final route lifetime");
        if (mode == Mode::once) continue;
        auto& behavior = layer.behaviors.create(0, 0, feet());
        behavior.state = viewer::ZombieState::investigating;
        behavior.target = feet() + glm::vec3(0, 0, 10);
        layer.updateBehavior(.1f, viewer::ZombiePlayer{feet() - glm::vec3(0, 0, 10)}, world);
        require(!layer.scenarioDestination(0) && !nav->pathUsedBytes() && nav->stats().requests == searches,
                "A gameplay takeover left a patrol or its waypoints active");
    }
}

void autonomousMovementAndStop() {
    const viewer::CollisionWorld world(terrain());
    auto layer = scripted({{-40,5,-20}}, {{40,5,-20}});
    const auto route = layer.navigation()->pathFor(0);
    require(route != 0, "Scripted movement was not preplanned");
    const auto revision = layer.renderUpdates().since(0).revision;
    layer.renderUpdates().acknowledge(revision);
    layer.updateBehavior(.1f, viewer::ZombiePlayer{{10000,5,10000}}, world);
    require(layer.instances[0].restRoot[3].x > -40 && layer.behaviors.entries().empty(),
            "A distant scenario zombie was suspended by player perception");
    const auto started = layer.renderUpdates().since(revision);
    require(started.ids && !layer.renderUpdates().transformOnly(0),
            "Starting a walk needs the new clip as well as a transform");
    layer.renderUpdates().acknowledge(started.revision);
    for (int step = 0; step < 10; ++step) {
        const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
        const auto behind = feet - glm::vec3(layer.instances[0].restRoot[2]) * 10.f;
        layer.updateBehavior(.1f, viewer::ZombiePlayer{behind}, world);
        require(std::abs(glm::distance(feet, glm::vec3(layer.instances[0].restRoot[3])) - .12f) < .0001f &&
                layer.instances[0].walking && layer.navigation()->pathFor(0) == route,
                "Idle perception reset a preplanned route or moved it twice in one step");
    }
    viewer::SimulationClock::instance().advance(11);
    const auto beforeExpiration = glm::vec3(layer.instances[0].restRoot[3]);
    layer.updateBehavior(.1f, viewer::ZombiePlayer{beforeExpiration - glm::vec3(layer.instances[0].restRoot[2]) * 10.f}, world);
    require(layer.navigation()->pathFor(0) == route && layer.instances[0].restRoot[3].x > beforeExpiration.x,
            "Expiring an idle behavior stopped initial scenario travel");
    const auto changes = layer.renderUpdates().since(started.revision);
    require(!changes.full && changes.ids && *changes.ids == std::vector<std::size_t>{0} &&
            layer.renderUpdates().boundsChanged(0) && layer.renderUpdates().transformOnly(0),
            "Scenario movement did not publish the changed render bounds");
    for (int step = 0; step < 1000 && !layer.scenarioFinished(0); ++step)
        layer.updateBehaviorForPlayers(.1f, {}, world, 0);
    const auto final = glm::vec3(layer.instances[0].restRoot[3]);
    require(layer.scenarioFinished(0) && glm::length(final - glm::vec3(40,5,-20)) <= 1e-4f && !layer.instances[0].walking,
            "No-player scenario movement failed to arrive and stop");
    require(layer.navigation()->stats().requests == 1 && !layer.navigation()->pathFor(0),
            "A fixed scenario route was needlessly replanned or leaked on arrival");
    std::vector<std::size_t> ids;
    layer.queryLivingNear(final, .1f, ids);
    require(ids == std::vector<std::size_t>{0}, "Scenario locomotion did not update the spatial index");
    layer.queryLivingNear({-40,5,-20}, .1f, ids);
    require(ids.empty(), "Scenario movement left stale spatial membership");
    const auto collect = [&](std::size_t id) { ids.push_back(id); return true; };
    layer.visitReplicationNear({-40,5,-20}, .1f, collect);
    require(ids.empty(), "Scenario movement left stale replication membership");
    layer.visitReplicationNear(final, .1f, collect);
    require(ids == std::vector<std::size_t>{0}, "Replication lost a walker after crossing cells");
    layer.setPerceptionStaggering(false);
    layer.updateBehavior(.1f, viewer::ZombiePlayer{{50,5,-20}}, world);
    require(layer.instances[0].restRoot[3].x > final.x && layer.behaviors.find(0) &&
            layer.behaviors.find(0)->state == viewer::ZombieState::chasing,
            "An arrived scenario zombie no longer reacts to normal player sight");
    require(!layer.scenarioDestination(0) && !layer.navigation()->pathFor(0) &&
                layer.navigation()->stats().requests == 1,
            "An arrived actor requested a path when perception took over");
}

void perceptionDisabledKeepsRoutes() {
    const viewer::CollisionWorld world(terrain());
    auto layer = scripted({{-40, 5, -20}}, {{40, 5, -20}});
    const auto route = layer.navigation()->pathFor(0);
    layer.setPerceptionEnabled(false);
    for (int step = 0; step < 20; ++step) {
        layer.updateBehaviorForPlayers(.1f, {{{-40, 5, -10}}}, world, step*.1);
        layer.makeNoise({-30, 5, -20}, 100);
        require(layer.behaviors.entries().empty() && layer.behaviorStats().activationCandidates == 0 &&
                layer.behaviorStats().hearingCandidates == 0,
                "Disabled perception must not activate scenario zombies for nearby players or noise");
    }
    require(layer.instances[0].restRoot[3].x > -38 && layer.instances[0].walking &&
            layer.navigation()->pathFor(0) == route && layer.navigation()->stats().requests == 1,
            "Disabling perception must preserve autonomous movement on its preplanned route");
}

void gameplayOverridesInitialTravel() {
    const viewer::CollisionWorld world(terrain());
    auto layer = scripted({{-20,5,0}}, {{20,5,0}});
    const auto before = glm::vec3(layer.instances[0].restRoot[3]);
    layer.updateBehavior(.1f, viewer::ZombiePlayer{{-20,5,10}}, world);
    const auto after = glm::vec3(layer.instances[0].restRoot[3]);
    require(!layer.scenarioDestination(0) && layer.behaviors.find(0) &&
            layer.behaviors.find(0)->state == viewer::ZombieState::chasing &&
            layer.behaviors.find(0)->target == glm::vec3(-20,5,10),
            "Normal player sight did not replace the initial scenario destination");
    require(!layer.navigation()->pathFor(0) && layer.navigation()->stats().requests == 1 &&
            std::abs(glm::distance(before, after) - .3f) < .0001f && after.z > .29f,
            "Gameplay takeover used the old route or advanced both routes in one step");

    // The actor remains ordinary even after its behavior expires and is
    // recreated by sight; a moving player must never request another route.
    layer.behaviors.remove(0);
    for (int frame = 0; frame < 40; ++frame)
        layer.updateBehavior(.1f, viewer::ZombiePlayer{{-20,5,10 + frame * .1f}}, world);
    require(!layer.scenarioDestination(0) && !layer.navigation()->pathFor(0) &&
                layer.navigation()->stats().requests == 1,
            "A converted behavior actor reacquired scenario navigation");

    auto investigate = scripted({{-20,5,0}}, {{20,5,0}});
    auto& behavior = investigate.behaviors.create(0, 0, glm::vec3(investigate.instances[0].restRoot[3]));
    behavior.state = viewer::ZombieState::investigating;
    behavior.target = {-20,5,10};
    investigate.updateBehavior(.1f, viewer::ZombiePlayer{{-20,5,-10}}, world);
    require(!investigate.scenarioDestination(0) && investigate.instances[0].restRoot[3].z > .11f &&
            std::abs(investigate.instances[0].restRoot[3].x + 20) < .0001f,
            "An investigation goal did not replace initial scenario travel");

    auto listener = scripted({{-20,5,0}}, {{20,5,0}});
    listener.updateBehavior(.1f, viewer::ZombiePlayer{{-20,5,-10}}, world);
    const auto feet = glm::vec3(listener.instances[0].restRoot[3]);
    const auto initial = listener.navigation()->pathFor(0);
    listener.makeNoise(feet + glm::vec3(0,0,10), 150);
    require(listener.behaviors.find(0)->state == viewer::ZombieState::looking,
            "An initially travelling zombie no longer reacts to noise");
    listener.updateBehaviorForPlayers(.1f, {}, world, 0);
    require(glm::vec3(listener.instances[0].restRoot[3]) == feet && listener.navigation()->pathFor(0) == initial,
            "A looking reaction lost the initial route or travelled while turning");
    for (int step = 0; step < 20; ++step) listener.updateBehaviorForPlayers(.1f, {}, world, 0);
    require(listener.scenarioDestination(0) && listener.instances[0].restRoot[3].x > feet.x &&
            listener.navigation()->pathFor(0) == initial && listener.navigation()->stats().requests == 1,
            "Initial travel did not resume after a look reaction without a gameplay destination");
}

void teleportDeathAndCrowd() {
    const viewer::CollisionWorld world(terrain());
    auto layer = scripted({{-20,5,0}}, {{20,5,0}});
    layer.updateBehaviorForPlayers(.1f, {}, world, 0);
    auto& instance = layer.instances[0];
    instance.transform = instance.restTransform = instance.restRoot = glm::translate(glm::mat4(1), glm::vec3(-40,5,0));
    layer.rebuildSpatialIndex();
    layer.updateBehaviorForPlayers(.1f, {}, world, 0);
    require(instance.restRoot[3].x == -40 && !layer.navigation()->pathFor(0) &&
                layer.navigation()->stats().requests == 1, "A teleport automatically searched for a replacement route");
    layer.setRagdollPalette(0, {});
    const auto deadPosition = glm::vec3(instance.restRoot[3]);
    layer.updateBehaviorForPlayers(1, {}, world, 0);
    require(layer.scenarioFinished(0) && glm::vec3(instance.restRoot[3]) == deadPosition && !layer.navigation()->pathFor(0),
            "Scenario movement continued after ragdoll/death");
    // The full solver at 10 Hz and cached distant travel at 60 Hz must
    // both let a head-on pair pass without losing their original routes.
    for (int hz : {10, 60}) {
        const float dt = 1.f / hz;
        const std::vector<glm::vec3> goals{{4,5,0},{-4,5,0}};
        auto crowd = scripted({goals[1], goals[0]}, goals);
        const auto feet = [&](int id) { return glm::vec3(crowd.instances[id].restRoot[3]); };
        bool checkedNeighbor = false;
        for (int step = 0; step < 12 * hz; ++step) {
            const glm::vec3 before[]{feet(0), feet(1)};
            crowd.updateBehaviorForPlayers(dt, {}, world, 0);
            // The counters reset each frame and the pair finishes far apart.
            checkedNeighbor |= crowd.crowdStats().neighborChecks > 0;
            require(glm::distance(feet(0), feet(1)) >= .5999f,
                    "Scripted zombies bypassed crowd collision");
            for (int id = 0; id < 2; ++id)
                require(glm::distance(before[id], feet(id)) <= 1.2f * dt + .0001f,
                        "Passing another traveler exceeded walking speed");
        }
        require(checkedNeighbor, "Scripted movement did not consult the existing crowd guard");
        for (int id = 0; id < 2; ++id)
            require(crowd.scenarioFinished(id) && glm::distance(feet(id), goals[id]) <= 1e-4f,
                    "Head-on travelers failed to pass and reach their goals");
        require(crowd.navigation()->stats().requests == 2, "Passing another traveler triggered a new path search");
    }
}
}

int main() {
    try {
        idlePopulationNeedsOnlyGround();
        spawnClearance();
        mixedMovementPlansOnlyTravelers();
        randomPopulationAndColdLoad();
        multipleHordesAndOptionalRegions();
        worldRegionsIgnoreGeographicMetadata();
        namedGroupLayouts();
        distinctTravelEndpoints();
        orderedPlacement();
        disconnectedDestinationsAndBoundedFailure();
        redeployTravelers();
        routeCycles();
        autonomousMovementAndStop();
        perceptionDisabledKeepsRoutes();
        gameplayOverridesInitialTravel();
        teleportDeathAndCrowd();
        std::cout << "scenario seeded placement/cold routes/autonomous stop/collision tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
