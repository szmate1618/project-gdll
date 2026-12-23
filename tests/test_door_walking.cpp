#include "collision_world.hpp"
#include "door_layer.hpp"
#include "fps_controller.hpp"
#include "floorplan_layer.hpp"
#include "physics_world.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void quad(viewer::Model& model, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d,
          const std::string& name, const glm::mat4& node, bool detail = false, bool low = false) {
    viewer::Primitive primitive;
    const auto normal = glm::normalize(glm::cross(b - a, c - a));
    for (const auto p : {a, b, c, d}) {
        viewer::Vertex v;
        v.position = glm::vec3(glm::inverse(node) * glm::vec4(p, 1));
        v.normal = glm::transpose(glm::mat3(node)) * normal;
        primitive.vertices.push_back(v);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    model.draws.push_back({model.primitives.size(), node, name, detail ? 120.0f : 0, low,
                          detail ? "building_test" : ""});
    model.primitives.push_back(std::move(primitive));
}
void wall(viewer::Model& model, float left, float bottom, float right, float top,
          const std::string& name, const glm::mat4& node, bool detail, bool low = false) {
    quad(model, {left, bottom, 0}, {right, bottom, 0}, {right, top, 0}, {left, top, 0}, name, node, detail, low);
}
viewer::Model fixture(const glm::mat4& node = glm::mat4(1)) {
    viewer::Model model;
    quad(model, {-20, 0, -20}, {-20, 0, 20}, {20, 0, 20}, {20, 0, -20}, "terrain", node);
    wall(model, -3, -.08f, 3, 3, "building_test_walls", node, true, true);
    wall(model, -3, -.08f, -.5f, 3, "building_test_detailed_walls", node, true);
    wall(model, .5f, -.08f, 3, 3, "building_test_detailed_walls", node, true);
    wall(model, -.5f, 2.1f, .5f, 3, "building_test_detailed_walls", node, true);
    wall(model, -.5f, -.08f, .5f, 2.1f, "building_test_doors", node, true);
    // Glass never creates a walkable opening in the coarse collision shell.
    wall(model, 1.5f, .9f, 2.5f, 2.1f, "building_test_windows", node, true);
    return model;
}
void walk(viewer::FPSController& player, const viewer::CollisionWorld& world, float yaw = -90, bool run = false) {
    // Approach the doorway already at speed, so this fixture isolates clearance.
    auto state = player.movementState();
    state.horizontalVelocity = glm::vec2(std::cos(glm::radians(yaw)), std::sin(glm::radians(yaw))) * player.movementSpeed(run);
    player.restoreMovement(state);
    for (int i = 0; i < 120; ++i) player.update(1.0f / 120, {1, 0, yaw, run, false}, world);
}
void settleStance(viewer::FPSController& player, const viewer::CollisionWorld& world, viewer::FPSInput input) {
    input.toggleProne = false;
    input.forward = input.right = 0;
    const float seconds = player.config().crouchTransitionSeconds + player.config().proneTransitionSeconds + .02f;
    for (int i = 0; i < int(std::ceil(seconds * 120)); ++i) player.update(1.f / 120, input, world);
}
void open(viewer::DoorLayer& doors, viewer::PhysicsWorld& physics) {
    const auto& p = doors.panel(0);
    const auto free = p.center + glm::cross(glm::vec3(0, 1, 0), p.outward) * (p.halfExtents.x * .9f);
    for (int i = 0; i < 180; ++i) {
        const auto point = glm::vec3(doors.transform(0) * glm::inverse(p.closedTransform) * glm::vec4(free, 1));
        doors.applyForce(0, glm::cross(glm::vec3(0, -1, 0), point - p.hinge) * 100.0f, point);
        physics.step(1.0f / 60);
    }
}

void closedAndOpenPassage(const glm::mat4& node, bool run) {
    auto model = fixture(node);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    require(!world.contacts({0, .002f, .15f}, .3f, 1.8f).empty(), "An inactive closed door must physically block the capsule");
    require(doors.activeCount() == 0, "Collision queries must not activate or mutate door physics");
    require(!world.lineOfSight({0, 1, 1}, {0, 1, -1}), "A closed physical door must block sight");
    viewer::FPSController player;
    require(player.spawn({0, 1.7f, 1.5f}, world), "Player must spawn in front of the door");
    const auto spawn = player.feet();
    require(!player.startFalling({0, 1.702f, .15f}, world) && player.feet() == spawn && player.grounded(),
            "Falling placement must reject a closed live door without changing the player");
    walk(player, world, -90, run);
    require(player.feet().z >= .319f, "Walking/running must stop against the 4 cm closed door collider");
    open(doors, *physics);
    require(world.lineOfSight({0, 1, 1}, {0, 1, -1}), "An uncovered doorway must allow sight in both directions");
    require(world.lineOfSight({0, 1, -1}, {0, 1, 1}), "Doorway sight must also work from inside");
    viewer::FPSController inOpening;
    require(inOpening.startFalling({0, 1.702f, 0}, world),
            "Falling placement must accept a clear open doorway");
    walk(player, world, -90, run);
    require(player.feet().z < -1, "Walking/running must cross the opening once the panel is physically clear");
    require(std::abs(player.feet().y) < .01f && player.grounded(), "Door traversal must keep terrain support");
    player.teleport({0, .002f, -1.5f});
    walk(player, world, 90, run);
    require(player.feet().z > 1, "The same open doorway must be traversable from inside to outside");
    require(!world.contacts({.4f, .002f, 0}, .3f, 1.8f).empty(), "A capsule overlapping the jamb must still hit masonry");
    require(!world.contacts({0, .002f, 0}, .3f, 2.3f).empty(), "The doorway lintel must block an over-height capsule");
    require(!world.contacts({2, .002f, .15f}, .3f, 1.8f).empty(), "Window locations must retain solid walking collision");
    const auto collider = doors.colliders({-2, 0, -2}, {2, 3, 2}).at(0);
    require(!inOpening.startFalling({collider.center.x, 1.702f, collider.center.z}, world),
            "Falling placement must reject the swung live panel");
    require(!world.contacts({collider.center.x, .002f, collider.center.z}, .3f, 1.8f).empty(),
            "An open panel must still block a capsule that tries to occupy its physical location");
    require(!world.lineOfSight(collider.center + glm::vec3(0, 0, .4f), collider.center - glm::vec3(0, 0, .4f)),
            "Sight through the swung panel must remain blocked");
    require(!world.debugLines(collider.center, 2).empty(), "Collision overlay must include the moving door");
}

void partialClearanceUsesCapsuleGeometry() {
    auto model = fixture();
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    const auto& p = doors.panel(0);
    doors.applyImpulse(0, p.outward * 20.0f, p.center + glm::vec3(.45f, 0, 0));
    int steps = 0;
    while (doors.angle(0) < glm::radians(35.0f) && steps++ < 120) physics->step(1.0f / 60);
    require(doors.angle(0) > glm::radians(35.0f) && doors.angle(0) < glm::radians(40.0f), "Fixture must leave a narrow gap");
    viewer::FPSController player;
    require(player.spawn({0, 1.7f, 1.5f}, world), "Standard player must spawn before the partial door");
    walk(player, world);
    require(player.feet().z > 0, "A partially open panel must block a capsule too wide for the remaining gap");
    viewer::FPSConfig small;
    small.radius = .04f;
    viewer::FPSController narrow(small);
    require(narrow.spawn({.44f, 1.7f, 1.5f}, world), "Narrow test capsule must spawn before the same gap");
    walk(narrow, world);
    require(narrow.feet().z < -1, "The same door pose must pass a capsule that physically fits the remaining gap");
}

void legacyOverlayKeepsVisibleWall() {
    auto model = fixture();
    for (auto& draw : model.draws) { draw.lowDetail = false; draw.detailGroup.clear(); }
    model.draws[1].detailDistance = 0; // Uncut legacy shell is always visible.
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    open(doors, *physics);
    require(!world.contacts({0, .002f, .15f}, .3f, 1.8f).empty(), "Legacy overlay maps must not gain invisible holes through their visible walls");
}

void generatedMapPassage(const std::filesystem::path& path) {
    auto model = viewer::loadModel(path);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    require(doors.count() > 0, "Generated fixture must contain hinged door panels");
    // Select a clear, nearly flat approach using actual rendered terrain and
    // static collision. Do not assume the configured map's origin or elevations.
    const auto feetAt = [&](glm::vec3 position) -> std::optional<glm::vec3> {
        const auto hit = world.groundAt(position.x, position.z, model.boundsMin.y - 1, model.boundsMax.y + 1, true);
        if (!hit || hit->normal.y < .99f) return std::nullopt;
        position.y = hit->height + .3f * (1 / hit->normal.y - 1) + .01f;
        return position;
    };
    for (std::size_t i = 0; i < std::min<std::size_t>(doors.count(), 512); ++i) {
        const auto& p = doors.panel(i);
        const auto approach = feetAt(p.center + p.outward * .9f);
        const auto threshold = feetAt(p.center);
        if (!approach || !threshold || !world.contacts(*approach, .3f, 1.8f).empty() ||
            world.contacts(*threshold, .3f, 1.8f).empty() || world.insideBuilding(*approach, .3f, 1.8f)) continue;
        const auto freeEdge = p.center + glm::cross(glm::vec3(0, 1, 0), p.outward) * (p.halfExtents.x * .9f);
        for (int step = 0; step < 180; ++step) {
            const auto point = glm::vec3(doors.transform(i) * glm::inverse(p.closedTransform) * glm::vec4(freeEdge, 1));
            doors.applyForce(i, glm::cross(glm::vec3(0, -1, 0), point - p.hinge) * 100.0f, point);
            physics->step(1.0f / 60);
        }
        bool corridorClear = true;
        for (const float distance : {-.7f, -.4f, 0.0f, .4f, .7f}) {
            const auto feet = feetAt(p.center + p.outward * distance);
            if (!feet || !world.contacts(*feet, .3f, 1.8f).empty()) corridorClear = false;
        }
        if (!corridorClear) continue;
        viewer::FPSController player;
        player.teleport(*approach);
        walk(player, world, glm::degrees(std::atan2(-p.outward.z, -p.outward.x)));
        require(glm::dot(player.feet() - p.center, p.outward) < -.5f,
                "A player must traverse an actual generated doorway after its physical panel moves clear");
        require(player.grounded(), "Actual-map doorway traversal must preserve ground support");
        std::cout << "Traversed generated door " << i << " of " << doors.count() << "; collision triangles: "
                  << world.stats().triangles << '\n';
        return;
    }
    throw std::runtime_error("Could not find a clear generated doorway for the walking regression");
}
void raisedEntrancePassage(const char* path) {
    auto model = viewer::loadModel(path);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    // Consume actual Python-generated surfaces after glTF export and loading.
    const auto exteriorDoors = doors.count();
    for (const float side : {-1.f, 1.f}) {
        viewer::FPSController player;
        require(player.spawn({6 + side * 3.2f, 1.7f, .6f}, world), "Must spawn beside the side ramp");
        viewer::FPSInput input;
        input.forward = 1; input.yawDegrees = side < 0 ? 0 : 180;
        auto approach = player.movementState();
        approach.horizontalVelocity = {-side * 3, 0}; // Approach the ramp at walking speed.
        player.restoreMovement(approach);
        for (int step = 0; step < 128; ++step) player.update(1.f / 120, input, world);
        require(std::abs(player.feet().x - 6) < .2f && player.feet().y > 1 && player.grounded(),
                "Both exported side ramps must let a standing player walk onto the landing");
    }
    for (const float side : {-1.f, 1.f}) {
        viewer::FPSController player;
        require(player.spawn({6 + side * 1.2f, 1.7f, 2}, world), "Must spawn before a ramp cheek");
        viewer::FPSInput input;
        input.toggleProne = true;
        player.update(1.f / 120, input, world);
        settleStance(player, world, input);
        input.toggleProne = false; input.forward = 1; input.yawDegrees = -90;
        for (int step = 0; step < 240; ++step) player.update(1.f / 120, input, world);
        require(player.feet().z > 1.2f,
                "The triangular front cheeks must block crawling through the sloping ramp sides");
    }
    viewer::FloorplanLayer floors(model, doors, world);
    floors.update({{6, .5f, 20.1f}});
    require(!floors.residentCount(), "A distant crawl opening must not load the building");
    floors.update({{6, .5f, 19.9f}});
    require(floors.residentCount() == 1, "A crawl opening must load floors with both doors still closed");
    const auto revision = world.runtimeRevision();
    floors.update({{6, .5f, 2}});
    require(world.runtimeRevision() == revision, "Approaching the same gap rebuilt the floor");
    floors.update({{6, .5f, 31}});
    require(!floors.residentCount(), "An unobserved crawl opening pinned the floor");
    floors.update({{6, 1.7f, 2}});
    require(floors.residentCount() == 1, "Returning to the crawl opening did not restore the floor");
    for (const bool prone : {false, true}) {
        viewer::FPSController player;
        require(player.spawn({6, 1.7f, 2}, world), "Must spawn in front of the raised landing");
        viewer::FPSInput input;
        input.crouch = !prone; input.toggleProne = prone;
        player.update(1.f / 120, input, world);
        settleStance(player, world, input);
        input.toggleProne = false; input.forward = 1; input.yawDegrees = -90;
        for (int step = 0; step < 480; ++step) player.update(1.f / 120, input, world);
        if (prone) {
            require(player.feet().z < -.6f && player.feet().y < .2f,
                    "A prone player must crawl under the landing and closed doorway into the space below the interior floor");
            require(player.stance() == viewer::PlayerStance::Prone,
                    "The landing overhead must keep the crawling stance");
            input = {};
            input.toggleProne = true;
            player.update(1.f / 120, input, world);
            settleStance(player, world, input);
            require(player.feet().y + player.bodyHeight() < 1.02f,
                    "Standing after a crawl must not pass through the interior floor");
        } else {
            require(player.feet().z > 1.2f,
                    "A landing with less than crouching clearance must block a crouched player");
        }
    }
    // Simulate arriving in an unloaded shell before the next streaming update.
    // Opening the door to leave must not trap the player in the new slab.
    floors.update({});
    viewer::FPSController inside;
    inside.teleport({6,.22f,-1.7f});
    inside.update(.1f, {}, world);
    const auto oldFeet = inside.feet();
    require(inside.grounded() && oldFeet.y < .3f, "Late entry fixture needs the bare terrain");
    for (std::size_t i = 0; i < exteriorDoors; ++i) doors.setAngle(i, 1.6f);
    floors.update({inside.eyePosition()});
    inside.update(.1f, {}, world);
    require(inside.grounded() && inside.feet().y > .99f && glm::distance(inside.feet(),oldFeet) <= 2.f &&
            world.contacts(inside.feet(),inside.bodyRadius(),inside.bodyHeight()).empty(),
            "The player stayed embedded when the exit door loaded the interior");
    for (int step = 0; step < 140; ++step) inside.update(1.f / 120, {1,0,90}, world);
    require(inside.feet().z > .3f, "Player could not walk out after the floor loaded");

    viewer::FPSController player;
    player.teleport({6, 1.012f, .6f});
    player.update(1.f / 120, {}, world);
    require(player.grounded(), "The raised landing must support the player before entry");
    viewer::FPSInput input;
    input.forward = 1; input.yawDegrees = -90;
    auto approach = player.movementState();
    approach.horizontalVelocity = {0, -3}; // Approach the raised doorway at walking speed.
    player.restoreMovement(approach);
    for (int step = 0; step < 60; ++step) player.update(1.f / 120, input, world);
    require(player.feet().z < -.5f && player.feet().y > .9f,
            "A raised doorway must admit a standing player from the landing");
}
} // namespace

void balconyPassage(const char* path) {
    auto model = viewer::loadModel(path);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    const auto exteriorCount = doors.count();
    require(exteriorCount == 3, "Balcony fixture must split upper, lower and rear doors into independent leaves");
    std::size_t lower = exteriorCount;
    for (std::size_t id = 0; id < exteriorCount; ++id)
        if (doors.panel(id).center.y < 2) lower = id;
    require(lower < exteriorCount, "A lower door must occupy the gap beneath the balcony");
    viewer::FloorplanLayer floors(model, doors, world);
    floors.update({{6, 1.2f, 1.8f}});
    require(!floors.residentCount(), "A closed lower door was mistaken for a permanent gap");
    doors.setAngle(lower, 1.6f);
    floors.update({{6, 1.2f, 1.8f}});
    require(floors.residentCount() == 1, "Opening only the lower door must stream the building interior");
    const auto& plan = floors.resident().begin()->second;
    require(std::abs(plan.floor - 1.16f) < .01f && plan.upperFloors.size() == 1,
            "Lower doors must preserve the main floor datum and existing storey count");
    require(plan.basementFloor && plan.stairs.size() == 2,
            "A balcony house with an upstairs flight must also have a basement flight");
    require(floors.navigationGraph(plan.name), "Basement interiors must also publish navigation graphs");
    const auto& stair = plan.stairs.back();
    require(plan.rooms.at(stair.room).storey == viewer::HouseFloorplan::basementStorey &&
            plan.rooms.at(stair.room).entrances == std::vector<std::size_t>{lower},
            "The lower exterior door must belong to the basement room");
    require(stair.ramp == plan.stairs.front().ramp && std::abs(stair.top.y - plan.floor - .01f) < .001f,
            "Basement flight must sit directly below the existing upward flight and meet the ground floor");
    for (const bool opened : {false, true}) {
        doors.setAngle(lower, opened ? 1.6f : 0.f);
        viewer::FPSController player;
        require(player.spawn({6, 1.7f, 2.5f}, world), "Must spawn before the lower door");
        viewer::FPSInput input; input.crouch = true;
        settleStance(player, world, input);
        input.forward = 1; input.yawDegrees = -90;
        for (int frame = 0; frame < 300; ++frame) player.update(1.f / 120, input, world);
        require(opened ? player.feet().z < -.5f : player.feet().z > .2f,
                "The lower door must block entry when closed and permit crouched entry when opened");
    }
    viewer::FPSController balcony;
    balcony.teleport({6, plan.floor + .015f, .6f});
    viewer::FPSInput outward; outward.forward = 1; outward.yawDegrees = 90;
    for (int frame = 0; frame < 120; ++frame) balcony.update(1.f / 120, outward, world);
    require(balcony.feet().z < 1.2f && balcony.feet().y > plan.floor - .05f,
            "The alpha-masked front guard must prevent walking off the balcony");
    viewer::CollisionWorld structure(plan.structure);
    const auto direction = glm::normalize(glm::vec3(stair.top.x - stair.bottom.x, 0, stair.top.z - stair.bottom.z));
    const auto hole = (stair.bottom + stair.top) * .5f;
    require(!structure.walkingGroundAt(hole.x, hole.z, stair.top.y - .005f, stair.top.y + .005f),
            "Basement staircase cutout must remove the ground-floor slab");
    for (const bool upward : {false, true}) {
        viewer::FPSController player;
        const auto start = upward ? stair.bottom - direction * .4f : stair.top + direction * .4f;
        player.teleport(start + glm::vec3(0, .015f, 0));
        viewer::FPSInput input; input.crouch = true;
        // Terrain is intentionally retained inside basements. Verify the
        // flight and slab opening independently of terrain obstruction.
        settleStance(player, structure, input);
        input.forward = 1;
        const auto heading = upward ? direction : -direction;
        input.yawDegrees = glm::degrees(std::atan2(heading.z, heading.x));
        bool arrived = false;
        for (int frame = 0; frame < 1200; ++frame) {
            player.update(1.f / 120, input, structure);
            const auto goal = upward ? stair.top : stair.bottom;
            if (glm::dot(player.feet() - goal, heading) > .2f && std::abs(player.feet().y - goal.y) < .1f) {
                arrived = true; break;
            }
        }
        if (!arrived) {
            const auto p = player.feet();
            std::cerr << "Basement " << (upward ? "up" : "down") << ": "
                      << stair.bottom.x << ',' << stair.bottom.y << ',' << stair.bottom.z << " -> "
                      << stair.top.x << ',' << stair.top.y << ',' << stair.top.z << "; feet "
                      << p.x << ',' << p.y << ',' << p.z << '\n';
        }
        require(arrived, "A crouched player must walk the basement staircase in both directions");
    }
}
void lowEntrancePassage(const char* path) {
    auto model = viewer::loadModel(path);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    require(!world.lineOfSight({6, .15f, .6f}, {6, .15f, -.6f}),
            "Masonry must close the wall beneath a low door independently of the panel");
    const auto exteriorCount = doors.count();
    viewer::FloorplanLayer floors(model, doors, world);
    floors.update({{6, 1.7f, 2}});
    require(!floors.residentCount(), "A solid step was mistaken for a permanent gap");
    for (std::size_t id = 0; id < exteriorCount; ++id) doors.setAngle(id, 1.6f);
    floors.update({{6, 1.7f, 2}});
    require(floors.residentCount() == 1, "A low entrance must retain a usable streamed interior");
    viewer::FPSController player;
    require(player.spawn({6, 1.7f, 2.5f}, world), "Must spawn before the low entrance");
    viewer::FPSInput input; input.forward = 1; input.yawDegrees = -90;
    for (int frame = 0; frame < 180; ++frame) player.update(1.f / 120, input, world);
    require(player.feet().z < -.5f && player.feet().y >= .29f && player.grounded(),
            "A standing player must step onto a 30 cm landing and enter without a ramp or jumping");
}
int main(int argc, char** argv) {
    try {
        closedAndOpenPassage(glm::mat4(1), false);
        closedAndOpenPassage(glm::rotate(glm::mat4(1), -glm::half_pi<float>(), glm::vec3(1, 0, 0)), true);
        partialClearanceUsesCapsuleGeometry(); legacyOverlayKeepsVisibleWall();
        if (argc == 2) generatedMapPassage(argv[1]);
        if (argc == 3 && std::string(argv[1]) == "--balcony-fixture") balconyPassage(argv[2]);
        else if (argc == 3 && std::string(argv[1]) == "--step-fixture") lowEntrancePassage(argv[2]);
        else if (argc == 3 && std::string(argv[1]) == "--entrances-fixture") raisedEntrancePassage(argv[2]);
        std::cout << "Door walking tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Door walking test failed: " << error.what() << '\n';
        return 1;
    }
}
