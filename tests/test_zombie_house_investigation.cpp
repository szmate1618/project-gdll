#include "house_fixture.hpp"
#include "zombie_layer.hpp"
#include "floorplan_layer.hpp"
#include "house_navigation.hpp"
#include "building_footprints.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::ZombieLayer noisePopulation(bool reverse) {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back(); layer.instances.resize(1002);
    for (auto& instance : layer.instances) instance.removed = true;
    layer.rebuildSpatialIndex();
    for (std::size_t index = 0; index < 1002; ++index) {
        const auto id = reverse ? 1001 - index : index;
        const glm::vec3 feet(40 + float(id % 32) * .8f, 0, float(id / 32) * .8f);
        const auto initial = id == 1000 ? viewer::ZombieState::hiding : id == 1001 ? viewer::ZombieState::midnight : viewer::ZombieState::idle;
        layer.activateInteriorZombie(id, glm::translate(glm::mat4(1), feet), initial, std::numeric_limits<double>::infinity());
    }
    return layer;
}
void noiseChance() {
    viewer::SimulationClock::instance().reset();
    auto first = noisePopulation(false), second = noisePopulation(true);
    const glm::vec3 sound(-10, 0, -10);
    first.makeNoise(sound, 100); second.makeNoise(sound, 100);
    std::size_t investigated = 0;
    for (std::size_t id = 0; id < 1000; ++id) {
        const auto* a = first.behaviors.find(id); const auto* b = second.behaviors.find(id);
        require(a && b && a->state == b->state, "Noise choices must replay independently of pool insertion order");
        if (a->state == viewer::ZombieState::investigating) {
            ++investigated; require(a->target == sound, "Hearing investigation must remember the actual sound position");
        } else require(a->state == viewer::ZombieState::looking, "Other ordinary hearers must keep the normal noise turn");
    }
    std::cout << "Noise-only investigations: " << investigated << "/1000\n";
    require(investigated >= 70 && investigated <= 130, "Noise-only investigation probability must be approximately ten percent");
    require(first.behaviors.find(1000)->state == viewer::ZombieState::hiding &&
            first.behaviors.find(1001)->state == viewer::ZombieState::midnight,
            "Noise investigation must not override hiding or midnight spawn policies");
}

struct Scene {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors{viewer::prepareDoorPanels(model), physics};
    viewer::CollisionWorld world{model, {}, &doors};
    viewer::FloorplanLayer floors{model, doors, world};
    explicit Scene(const glm::mat4& transform = glm::mat4(1)) : model(house_fixture::house(transform)) {
        doors.setAngle(1, .7f);
        floors.update({glm::vec3(transform * glm::vec4(0, 1.7f, 8, 1))});
        require(floors.residentCount() == 1, "Expected one house in the investigation fixture");
        for (std::size_t id = 0; id < doors.count(); ++id) if (doors.present(id))
            doors.setAngle(id, doors.panel(id).inward ? -1.5707963f : 1.5707963f);
    }
};
viewer::ZombieLayer investigator(Scene& scene, glm::vec3 from, glm::vec3 sound, std::size_t id = 0) {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back(); layer.instances.resize(id + 1);
    for (auto& instance : layer.instances) instance.removed = true;
    layer.rebuildSpatialIndex(); layer.activateInteriorZombie(id, glm::translate(glm::mat4(1), from));
    layer.setHouseNavigation(&scene.floors);
    auto* behavior = layer.behaviors.find(id);
    behavior->state = viewer::ZombieState::investigating; behavior->target = sound;
    return layer;
}

void searchPersistenceAndDirection() {
    Scene scene;
    const auto* graph = scene.floors.navigationGraph(scene.floors.resident().begin()->first);
    // The last observed motion points back toward the main room, away
    // from the actor's initial +Z facing and the side room.
    const auto hall = graph->roomAt({0, 0, 5});
    const auto ahead = graph->roomAt({-2, 0, 0});
    const auto farHall = graph->roomAt({0, 0, -5});
    require(hall && ahead && farHall && hall != ahead && ahead != farHall, "Expected three separate rooms");
    const auto start = graph->nodes()[graph->roomCenterNode(*hall)].point;
    auto& clock = viewer::SimulationClock::instance();
    const auto run = [&](std::size_t id, float playerX) {
        clock.reset();
        auto layer = investigator(scene, start, start, id);
        auto* behavior = layer.behaviors.find(id);
        behavior->state = viewer::ZombieState::chasing;
        behavior->targetVelocity = {0, -3};
        const viewer::ZombiePlayer hidden{{playerX, 0, 0}}; // Behind a solid side wall.
        constexpr float dt = 1.f / 60;
        bool left = false, right = false;
        std::vector<std::size_t> visited{*hall};
        for (int tick = 0; tick < 32 * 60; ++tick) {
            clock.advance(dt);
            layer.updateBehavior(dt, hidden, scene.world);
            const auto& instance = layer.instances[id];
            const auto feet = glm::vec3(instance.restRoot[3]);
            if (behavior->state == viewer::ZombieState::idle) {
                require(left && right && !instance.walking, "Search must turn both ways and finish stationary");
                require(behavior->idleSinceSeconds == clock.seconds(), "Search must start a fresh idle timeout");
                return std::make_pair(tick, visited);
            }
            require(behavior->state == viewer::ZombieState::searching && behavior->target == start &&
                    behavior->targetVelocity == glm::vec2(0, -3), "Search replaced a remembered sighting with a guessed position");
            if (tick < 120)
                require(!instance.walking && glm::distance(feet, start) < .01f, "Scan must turn in place");
            if (glm::distance(feet, start) < .01f) {
                left |= instance.restRoot[2].x < -.5f;
                right |= instance.restRoot[2].x > .5f;
            }
            if (const auto room = graph->roomAt(feet); room && *room != visited.back()) visited.push_back(*room);
        }
        throw std::runtime_error("Indoor search exceeded its time budget");
    };
    const auto brief = run(0, 40), normal = run(1, 40), persistent = run(4, 40), relentless = run(7, 40);
    require(brief.first < normal.first && normal.first >= 240 && normal.first <= 480 &&
            brief.second.size() == 1 && normal.second.size() == 1, "Short and normal searches must stay in the room");
    require(persistent.second == std::vector<std::size_t>{*hall, *ahead},
            "Persistent search must follow the remembered direction into one neighboring room");
    require(relentless.second == std::vector<std::size_t>{*hall, *ahead, *farHall} && relentless.first <= 1801,
            "Longest search must check two rooms without doubling back or exceeding 30 seconds");
    require(run(7, -40) == relentless, "A hidden player's live position must not steer the search");

    // With no playable door animation, a blocked search can only time out.
    for (std::size_t id = 0; id < scene.doors.count(); ++id)
        if (scene.doors.present(id)) scene.doors.setAngle(id, 0);
    const auto blocked = run(7, 40);
    require(blocked.first >= 1799 && blocked.first <= 1801 && blocked.second.size() == 1,
            "A closed door must block a search without extending the 30-second limit");
}

void searchingAfterSightLoss() {
    Scene scene;
    const glm::vec3 start(-2, .014f, 0), seen = start + glm::vec3(0, 0, 2);
    auto layer = investigator(scene, start, {});
    auto* behavior = layer.behaviors.find(0);
    behavior->state = viewer::ZombieState::idle;
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    constexpr float dt = 1.f / 60;
    std::vector<viewer::ZombiePlayer> players{{seen}};
    players.front().id = 12;
    layer.updateBehaviorForPlayers(dt, players, scene.world, clock.seconds());
    require(behavior->state == viewer::ZombieState::chasing && behavior->target == seen,
            "The player must first be seen inside the room");
    players.front().feet = {40, 0, 0};
    for (int tick = 0; tick < 90 && behavior->state == viewer::ZombieState::chasing; ++tick) {
        clock.advance(dt);
        layer.updateBehaviorForPlayers(dt, players, scene.world, clock.seconds());
    }
    require(behavior->state == viewer::ZombieState::searching && behavior->target == seen &&
            glm::distance(glm::vec3(layer.instances[0].restRoot[3]), seen) < .02f,
            "After losing sight, a direct indoor chase must reach the observation before scanning");
}

void searchInterruptions() {
    Scene scene;
    const auto& house = scene.floors.resident().begin()->first;
    const auto* graph = scene.floors.navigationGraph(house);
    const auto start = graph->nodes()[graph->roomCenterNode(graph->roomAt({0, 0, -5}).value())].point;
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    constexpr float dt = 1.f / 60;
    viewer::ZombiePlayer hidden{{40, 0, 0}};
    hidden.house = house;
    auto layer = investigator(scene, start, start);
    const auto step = [&](const viewer::ZombiePlayer& player) {
        clock.advance(dt);
        layer.updateBehavior(dt, player, scene.world);
    };
    step(hidden);
    auto* behavior = layer.behaviors.find(0);
    require(behavior->state == viewer::ZombieState::searching, "Reaching a sound's room must start a search");
    const glm::vec3 farther(0, 0, 5), nearer(-2, 0, 0);
    layer.makeNoise(farther, 21);
    layer.makeNoise({50, 0, 0}, 100);
    require(behavior->state == viewer::ZombieState::searching && behavior->target == start,
            "Inaudible and outside sounds must leave the indoor search alone");
    layer.makeNoise(farther, 50);
    require(behavior->state == viewer::ZombieState::houseInvestigating && behavior->target == farther,
            "A new audible footstep must interrupt the scan");
    for (int i = 0; i < 30; ++i) step(hidden);
    require(layer.instances[0].walking, "The redirected investigator must approach the new room");
    layer.makeNoise(nearer, 40);
    require(behavior->target == nearer && layer.instances[0].walking && !layer.instances[0].heardNoiseRevision,
            "Following a new room must not stop motion or replay an initial hearing reaction");
    for (int i = 0; i < 600 && behavior->state != viewer::ZombieState::searching; ++i) {
        if (i % 20 == 0) layer.makeNoise(nearer + glm::vec3(.1f, 0, 0), 40);
        step(hidden);
    }
    const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
    require(behavior->state == viewer::ZombieState::searching && graph->roomAt(feet) == graph->roomAt(nearer),
            "Repeated same-room footsteps must preserve progress to the latest room");
    layer.setPerceptionStaggering(false);
    const auto forward = glm::vec3(layer.instances[0].restRoot[2]);
    const viewer::ZombiePlayer visible{feet + forward * 1.8f};
    step(visible);
    require(behavior->state == viewer::ZombieState::chasing && behavior->target == visible.feet,
            "A fresh sighting must interrupt the search immediately");
    layer.makeNoise(farther, 60);
    require(behavior->target == visible.feet, "A sound must not override visible pursuit");

    auto scanning = investigator(scene, start, start);
    scanning.updateBehavior(dt, hidden, scene.world);
    const auto local = start + glm::vec3(1, 0, 0);
    for (int tick = 0; tick < 160; ++tick) {
        clock.advance(dt);
        if (tick % 20 == 0) scanning.makeNoise(local, 40);
        scanning.updateBehavior(dt, hidden, scene.world);
        if (scanning.behaviors.find(0)->state == viewer::ZombieState::idle) break;
        require(scanning.behaviors.find(0)->state == viewer::ZombieState::searching &&
                scanning.behaviors.find(0)->target == local && !scanning.instances[0].walking,
                "Local footsteps must update the scan without starting another walk");
    }
    require(scanning.behaviors.find(0)->state == viewer::ZombieState::idle,
            "Repeated footsteps in the current room must not restart the search clock");

    auto evicted = investigator(scene, start, start);
    evicted.updateBehavior(dt, hidden, scene.world);
    require(evicted.behaviors.find(0)->state == viewer::ZombieState::searching, "Expected active search before eviction");
    scene.floors.update({});
    hidden.house.reset();
    evicted.updateBehavior(dt, hidden, scene.world);
    require(evicted.behaviors.find(0)->state == viewer::ZombieState::idle, "Eviction must cancel a speculative search");
}

void walkingRoute(bool upstairs) {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto* graph = scene.floors.navigationGraph(plan.name);
    glm::vec3 from(0), goal(0); bool haveFrom = false, haveGoal = false;
    float farthest = -1;
    for (const auto& node : graph->nodes()) if (node.kind == viewer::HouseNavigationGraph::Kind::RoomCenter && node.storey == 0) {
        from = node.point; haveFrom = true; break;
    }
    for (const auto& node : graph->nodes()) if (node.kind == viewer::HouseNavigationGraph::Kind::RoomCenter && node.storey == (upstairs ? 1u : 0u)) {
        const float distance = glm::distance(from, node.point);
        if (distance > farthest) { farthest = distance; goal = node.point; haveGoal = true; }
    }
    require(haveFrom && haveGoal, "Walking fixture must contain its source and target rooms");
    const auto sound = goal + glm::vec3(0, 1.65f, 0);
    auto layer = investigator(scene, from, sound);
    // Deliberately retain a cached house while the observer is out of sight;
    // an investigation must follow the heard room, not track the live player.
    viewer::ZombiePlayer player{{300, 0, 300}}; player.house = plan.name;
    auto& clock = viewer::SimulationClock::instance(); clock.reset();
    constexpr float dt = 1.f / 60;
    bool entered = false, finished = false;
    for (int step = 0; step < 6000; ++step) {
        const auto before = glm::vec3(layer.instances[0].restRoot[3]);
        clock.advance(dt); layer.updateBehavior(dt, player, scene.world);
        const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
        require(glm::length(glm::vec2(feet.x - before.x, feet.z - before.z)) <= 1.2f * dt + .0002f,
                "Graph walking must preserve the normal investigation speed");
        for (const auto& contact : scene.world.contacts(feet, .3f, 1.8f, 0, .05f))
            require(contact.terrainSupport || contact.normal.y > .7f || contact.depth < .005f,
                    "Graph walking must not cross a wall or closed panel");
        if (const auto* behavior = layer.behaviors.find(0)) {
            require(behavior->state == viewer::ZombieState::houseInvestigating && behavior->target == sound,
                    "A same-house investigation must retain its special state and the heard sound position");
            entered = true;
        } else { finished = true; break; } // Completed idle entry is evicted for the distant observer.
    }
    const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
    std::cout << "House walk upstairs=" << upstairs << ": feet " << feet.x << ',' << feet.y << ',' << feet.z
              << " goal " << goal.x << ',' << goal.y << ',' << goal.z << " finished=" << finished << '\n';
    require(entered && finished && glm::distance(feet, goal) < .3f,
            "House investigation must reach the sound's room through its doors and ramps");
}
void rememberedDoor() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto* graph = scene.floors.navigationGraph(plan.name);
    const auto& door = plan.doors.at(0);
    const auto direction = door.panel.outward;
    auto threshold = door.panel.center;
    threshold.y = plan.floorHeight(door.storey) + .004f;
    const auto path = graph->pursuit(threshold - direction * .45f, threshold - direction * .1f,
                                     {direction.x, direction.z});
    require(!path.points.empty() && glm::distance(path.points.back().point, threshold + direction * .45f) < .02f,
            "An observed crossing must lead to the far door anchor after losing sight");
}

void crowdedInvestigation() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto& graph = *scene.floors.navigationGraph(plan.name);
    // Find a straight stretch with space to pass on both sides.
    glm::vec3 source{}, start{};
    bool found = false;
    for (const auto& node : graph.nodes()) {
        if (node.kind != viewer::HouseNavigationGraph::Kind::RoomCenter || node.storey) continue;
        for (const auto axis : {glm::vec3(1,0,0), glm::vec3(0,0,1)}) {
            const auto across = glm::vec3(axis.z,0,-axis.x);
            source = node.point + axis * 1.4f;
            start = node.point - axis * 1.4f;
            if (graph.clearFloorSegment(start, source) &&
                graph.clearFloorSegment(start + across, source + across) &&
                graph.clearFloorSegment(start - across, source - across)) {
                found = true; break;
            }
        }
        if (found) break;
    }
    require(found, "Expected open space for indoor passing");
    const auto run = [&](std::size_t id, bool obstruct) {
        viewer::ZombieHouseInvestigation routes;
        routes.setFloorplans(&scene.floors);
        viewer::ZombiePlayer hidden{{300, 0, 300}}; hidden.house = plan.name;
        viewer::ZombieCrowd crowd;
        crowd.reset(id + 2);
        viewer::ZombieInstance actor;
        actor.restRoot = glm::translate(glm::mat4(1), start);
        viewer::ZombieBehavior behavior;
        behavior.zombie = id;
        behavior.state = viewer::ZombieState::investigating;
        behavior.target = source;
        const auto blocker = (source + start) * .5f;
        if (obstruct) crowd.update(id + 1, blocker);
        constexpr float dt = 1.f / 60;
        for (int tick = 0; tick < 600; ++tick) {
            routes.updatePlayers(hidden, nullptr);
            crowd.beginStep(dt);
            const auto before = glm::vec3(actor.restRoot[3]);
            crowd.update(id, before);
            require(routes.prepare(behavior, before), "Investigator lost the indoor route");
            const bool arrived = routes.move(behavior, actor, dt, scene.world, crowd);
            const auto feet = glm::vec3(actor.restRoot[3]);
            require(behavior.target == source && glm::distance(feet, before) < .022f,
                    "Approaching a search spot must preserve the evidence and walking speed");
            require(!obstruct || glm::distance(feet, blocker) >= .599f, "Investigator passed through its neighbour");
            if (arrived) {
                require(graph.roomAt(feet) == graph.roomAt(source) && glm::distance(feet, source) < 3.f,
                        "A distributed investigation must stay close to the sound in its room");
                return feet;
            }
        }
        throw std::runtime_error("Investigation stalled in open floor space");
    };
    require(glm::distance(run(0, true), source) < .1f, "A stationary neighbour must not block a reachable sound");
    const auto first = run(1, false);
    require(first == run(1, false) && glm::distance(first, source) > .6f && glm::distance(first, run(2, false)) > .6f,
            "Investigators must choose distinct, repeatable nearby search positions");
}

void stairPursuit() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto& stair = plan.stairs.at(0);
    const auto delta = stair.top - stair.bottom;
    const auto axis = glm::normalize(glm::vec3(delta.x, 0, delta.z));
    const auto start = stair.bottom - axis * .45f + glm::vec3(0, .004f, 0);
    const auto landing = stair.top + axis * .45f;
    const auto sighting = glm::mix(stair.bottom, stair.top, .55f);
    const glm::vec2 velocity(axis.x, axis.z);
    const auto* graph = scene.floors.navigationGraph(plan.name);
    const auto up = graph->pursuit(start, sighting, velocity);
    const auto down = graph->pursuit(landing, sighting, -velocity);
    const glm::vec3 acrossOpening(start.x, landing.y, start.z);
    require(!graph->fixtureBlocksApproach(landing, acrossOpening),
            "The landing must keep its stair guidance when the approach crosses a floor opening");
    const auto flight = [](const auto& path) {
        for (const auto& p : path.points) if (p.stair) return p.stair;
        return std::optional<std::size_t>{};
    };
    require(flight(up) && flight(up)==flight(down) &&
            glm::distance(up.points.back().point, landing) < .02f &&
            glm::distance(down.points.back().point, start) < .02f,
            "The same stair must lead to the next landing in the last observed direction");
    viewer::ZombieHouseInvestigation routes;
    routes.setFloorplans(&scene.floors);
    viewer::ZombieCrowd crowd;
    crowd.reset(2);
    viewer::ZombieInstance actors[2];
    viewer::ZombieBehavior behaviors[2];
    for (std::size_t id=0; id<2; ++id) {
        const auto feet = start + glm::vec3(axis.z, 0, -axis.x) * (.75f * float(id));
        actors[id].restRoot = glm::translate(glm::mat4(1), feet);
        behaviors[id].zombie = id;
        behaviors[id].state = viewer::ZombieState::chasing;
        behaviors[id].target = sighting;
        behaviors[id].targetVelocity = velocity;
        crowd.update(id, feet);
    }
    const auto position = [&](int id) { return glm::vec3(actors[id].restRoot[3]); };
    constexpr float dt = 1.f / 60;
    bool waited = false, firstDone = false, secondDone = false;
    for (int step=0; step<900 && !secondDone; ++step) {
        routes.updatePlayers(viewer::ZombiePlayer{{300, 0, 300}}, nullptr);
        crowd.beginStep(dt);
        for (int id=firstDone ? 1 : 0; id<2; ++id) {
            auto& behavior = behaviors[id];
            const auto before = position(id);
            require(routes.prepare(behavior, before), "Lost the remembered flight without a live player in the house");
            const bool arrived = routes.move(behavior, actors[id], dt, scene.world, crowd);
            crowd.update(id, position(id));
            require(behavior.target == sighting && behavior.state == viewer::ZombieState::chasing,
                    "Landing guidance changed the last sighting or restarted pursuit");
            if (id == 1 && position(0).y > stair.bottom.y + .3f && position(0).y < stair.top.y - .3f) {
                require(position(1).y < stair.bottom.y + .1f, "Follower crowded an occupied flight");
                waited |= position(1) == before;
            }
            if (arrived) {
                require(glm::distance(position(id), landing) < .1f, "Pursuer stopped on the wrong storey");
                if (!id) { firstDone = true; routes.erase(id); crowd.erase(id); }
                else secondDone = true;
            }
        }
    }
    require(waited && firstDone && secondDone, "The stair queue must release the follower after the leader clears");
}
void turnAfterCrossing() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto& graph = *scene.floors.navigationGraph(plan.name);
    for (const auto& door : plan.doors) {
        const auto& panel = door.panel;
        auto sill = panel.center;
        sill.y = plan.floorHeight(door.storey) + .004f;
        const auto forward = panel.inward ? -panel.outward : panel.outward;
        const auto exit = sill + forward * .45f;
        const auto turn = exit + glm::normalize(panel.hinge - panel.center) * 1.4f;
        if (!graph.clearFloorSegment(exit, turn)) continue;
        const glm::vec3 chest(0, 1, 0);
        if (scene.world.lineOfSight(exit + chest, turn + chest)) continue;
        viewer::HouseNavigationPath path{graph.roomAt(exit), {{sill, door.id}, {exit, {}}, {turn, {}}}};
        graph.clearDoorTurn(path, 1, scene.doors);
        require(path.points.size() > 3 && path.points.back().point == turn,
                "A turn through the open leaf needs a local detour that preserves the destination");
        for (std::size_t i = 2; i < path.points.size(); ++i) {
            const auto a = path.points[i-1].point, b = path.points[i].point;
            require(graph.clearFloorSegment(a, b) && scene.world.lineOfSight(a + chest, b + chest),
                    "The turn must clear both room geometry and the live panel");
        }
        return;
    }
    throw std::runtime_error("Expected a door opening onto a clear turn toward the hinge");
}

void turnInsideStreetDoor() {
    // The street panel has a map-node transform, unlike runtime partitions.
    const auto transform = glm::translate(glm::mat4(1), {40, 0, -70}) *
                           glm::rotate(glm::mat4(1), .54f, glm::vec3(0, 1, 0));
    Scene scene(transform);
    const auto& plan = scene.floors.resident().begin()->second;
    const auto& graph = *scene.floors.navigationGraph(plan.name);
    constexpr std::size_t door = 1;
    const auto& panel = scene.doors.panel(door);
    auto sill = panel.center;
    sill.y = plan.floorHeight(0) + .004f;
    const auto exit = sill - panel.outward * .45f;
    const auto goal = exit + glm::normalize(panel.hinge - panel.center) * 1.4f;
    require(graph.clearFloorSegment(exit, goal), "Expected a clear floor behind the entrance");
    scene.doors.setRestraint(door, {.01f, true});
    for (float angle : {-90.f, -73.f}) {
        // At 73 degrees the clearance margin just overlaps the exit anchor.
        scene.doors.setAngle(door, glm::radians(angle));
        viewer::HouseNavigationPath path{graph.roomAt(exit), {{sill, door}, {exit, {}}, {goal, {}}}};
        graph.clearDoorTurn(path, 1, scene.doors);
        require(path.points.size() > 3 && path.points.back().point == goal,
                "The world-space street panel must divert the turn around its free end");
    }

    scene.doors.setAngle(door, glm::radians(-90.f));
    auto layer = investigator(scene, sill + panel.outward * 2.f, goal);
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    const viewer::ZombiePlayer absent{{300, 0, 300}};
    for (int tick = 0; tick < 420; ++tick) {
        clock.advance(1. / 60);
        layer.updateBehavior(1.f / 60, absent, scene.world);
        if (glm::distance(glm::vec3(layer.instances[0].restRoot[3]), goal) < .12f) return;
    }
    throw std::runtime_error("An investigator cut the first turn through the open street panel");
}

void crowdedStreetEntrance() {
    Scene scene;
    viewer::ZombieHouseInvestigation routes;
    routes.setFloorplans(&scene.floors);
    viewer::ZombieBehavior behavior;
    behavior.state = viewer::ZombieState::investigating;
    behavior.target = {0, 0, 4};
    require(routes.prepare(behavior, {0, 0, 7.75f}), "Expected an approach to the front entrance");
    // The front rank has been pushed past the outside waypoint. A second
    // body prevents backing up, but the open doorway ahead is clear.
    viewer::ZombieInstance leader;
    leader.restRoot = glm::translate(glm::mat4(1), glm::vec3(0, 0, 6.35f));
    viewer::ZombieCrowd crowd;
    crowd.reset(2);
    const glm::vec3 follower(0, 0, 6.95f);
    crowd.update(1, follower);
    constexpr float dt = 1.f / 60;
    for (int tick = 0; tick < 120; ++tick) {
        const auto feet = glm::vec3(leader.restRoot[3]);
        require(glm::distance(feet, follower) >= .599f, "The leader must respect the following body");
        if (feet.z < 5.6f) return;
        crowd.beginStep(dt);
        crowd.update(0, feet);
        require(routes.prepare(behavior, feet), "The queue must retain its route");
        routes.move(behavior, leader, dt, scene.world, crowd);
    }
    throw std::runtime_error("The leader must continue through the open door without backtracking");
}

void streetInvestigation() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto& graph = *scene.floors.navigationGraph(plan.name);
    const auto room = graph.roomAt({0, plan.floorHeight(1), -5});
    require(room && plan.rooms[*room].storey == 1, "Expected an upstairs destination");
    const auto upstairs = graph.nodes()[graph.roomCenterNode(*room)].point;
    const glm::vec3 street(4, 0, 10);
    using Travel = viewer::HouseNavigationPath::Travel;
    const glm::vec3 approaching(0, 0, 7.75f);
    const auto refreshed = graph.pursuit(approaching, upstairs, {}, nullptr, Travel::entering);
    require(!refreshed.points.empty() && refreshed.points.front().point.z < approaching.z,
            "A new observation must not send a pursuer backwards into the street queue");
    const viewer::ZombiePlayer absent{{300, 0, 300}};
    auto& clock = viewer::SimulationClock::instance();
    constexpr float dt = 1.f / 60;
    for (bool leaving : {false, true}) for (bool pursuit : {false, true}) {
        clock.reset();
        const auto start = leaving ? upstairs : street;
        const auto goal = leaving ? street : upstairs;
        const auto evidence = pursuit ? goal : goal + glm::vec3(0, 1.6f, 0);
        auto layer = investigator(scene, start, evidence);
        if (pursuit) {
            auto& behavior = *layer.behaviors.find(0);
            behavior.state = viewer::ZombieState::chasing;
            behavior.targetVelocity = {1, 0};
        }
        bool crossed = false, arrived = false;
        auto previous = start;
        for (int tick = 0; tick < 3600 && !arrived; ++tick) {
            clock.advance(dt);
            layer.updateBehavior(dt, absent, scene.world);
            const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
            if ((previous.z < 6) != (feet.z < 6)) {
                require(std::abs(feet.x) < .3f && std::abs(feet.y) < .2f,
                        "A street crossing must use the front opening on the ground floor");
                crossed = true;
            }
            if (const auto* actor = layer.behaviors.find(0))
                require(actor->target == evidence, "Entrance guidance must preserve the original observation");
            arrived = glm::distance(feet, goal) < .12f;
            previous = feet;
        }
        require(crossed && arrived, leaving ? "Resume the original investigation beyond the exit" :
                                              "Find the entrance and climb to the remembered room");
    }

    scene.doors.reset();
    // This investigator has no attack clips. With a sealed entrance it
    // must eventually leave the threshold clear, even across route retries.
    auto blocked = investigator(scene, street, upstairs);
    bool reached = false, withdrew = false;
    for (int tick = 0; tick < 65 * 60 && blocked.behaviors.find(0); ++tick) {
        clock.advance(dt);
        blocked.updateBehavior(dt, absent, scene.world);
        const auto z = blocked.instances[0].restRoot[3].z;
        require(z > 6, "Recovery cannot bypass a sealed entrance");
        reached |= z < 7;
        withdrew |= reached && z > 7.5f;
        if (const auto* b = blocked.behaviors.find(0))
            require(b->target == upstairs, "The original upstairs evidence must survive repositioning");
    }
    require(withdrew && !blocked.behaviors.find(0), "An inaccessible route must release a distant investigator");

    auto closed = investigator(scene, street, upstairs);
    for (int tick = 0; tick < 480; ++tick) {
        clock.advance(dt);
        closed.updateBehavior(dt, absent, scene.world);
    }
    const auto feet = glm::vec3(closed.instances[0].restRoot[3]);
    require(feet.z > 6 && feet.z < 7 && std::abs(feet.x) < .3f,
            "The route must line up with a closed panel without passing through it");
    scene.floors.update({});
    closed.updateBehavior(dt, absent, scene.world);
    require(closed.behaviors.find(0)->state == viewer::ZombieState::investigating,
            "Evicting the destination while outside must drop the crossing safely");
}

void eligibilityAndEviction() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto house = plan.name;
    const auto* graph = scene.floors.navigationGraph(plan.name);
    std::vector<glm::vec3> centers;
    for (const auto& node : graph->nodes()) if (node.kind == viewer::HouseNavigationGraph::Kind::RoomCenter) centers.push_back(node.point);
    auto layer = investigator(scene, centers.front(), centers.back());
    viewer::ZombiePlayer player{{300, 0, 300}};
    viewer::SimulationClock::instance().reset();
    layer.updateBehavior(.01f, player, scene.world);
    require(layer.behaviors.find(0)->state == viewer::ZombieState::investigating,
            "An outside player must not activate special house investigation");
    player.house = house;
    layer.updateBehavior(.01f, player, scene.world);
    require(layer.behaviors.find(0)->state == viewer::ZombieState::houseInvestigating,
            "A cached inside player and a loaded same-house graph must activate special investigation");
    scene.floors.update({});
    layer.updateBehavior(.01f, player, scene.world);
    require(layer.behaviors.find(0)->state == viewer::ZombieState::investigating,
            "An evicted graph must be released safely and fall back to ordinary investigation");
}
void hearingEntersHouseRoute() {
    Scene scene;
    const auto& plan = scene.floors.resident().begin()->second;
    const auto* graph = scene.floors.navigationGraph(plan.name);
    glm::vec3 from(0);
    for (const auto& node : graph->nodes()) if (node.kind == viewer::HouseNavigationGraph::Kind::RoomCenter && node.storey == 0) {
        from = node.point; break;
    }
    const auto sound = from + glm::vec3(0, 4.5f, 0); // A different room directly upstairs.
    auto layer = investigator(scene, from, sound);
    auto* behavior = layer.behaviors.find(0); behavior->state = viewer::ZombieState::idle;
    viewer::ZombiePlayer player{from + glm::vec3(0, 0, -140)}; player.house = plan.name;
    viewer::SimulationClock::instance().reset();
    layer.updateBehavior(.001f, player, scene.world); // Publish cached player membership without visual contact.
    bool investigated = false;
    for (int event = 0; event < 100 && !investigated; ++event) {
        layer.makeNoise(sound, 100);
        behavior = layer.behaviors.find(0);
        investigated = behavior->state == viewer::ZombieState::houseInvestigating;
        if (!investigated) behavior->state = viewer::ZombieState::idle;
    }
    require(investigated && behavior->target == sound && graph->roomAt(sound) != graph->roomAt(from),
            "Hearing alone, including a sound directly upstairs, must select the sound's room through the loaded house graph");
}
}
int main() {
    try {
        noiseChance(); rememberedDoor(); stairPursuit(); eligibilityAndEviction(); hearingEntersHouseRoute(); walkingRoute(false); walkingRoute(true);
        streetInvestigation(); crowdedStreetEntrance(); turnAfterCrossing(); turnInsideStreetDoor();
        searchPersistenceAndDirection(); searchingAfterSightLoss(); searchInterruptions(); crowdedInvestigation();
        std::cout << "Noise and graph-based house investigation tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
