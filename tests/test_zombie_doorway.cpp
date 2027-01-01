#include "zombie_doorway_fixture.hpp"
#include "zombie_doorway.hpp"
#include "zombie_chase.hpp"
#include "zombie_layer.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

struct Scene {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    viewer::DoorLayer doors;
    viewer::CollisionWorld world;
    glm::mat4 rotation;

    static viewer::Model geometry(bool outward, float width, float yaw) {
        auto model = viewer::test::doorway(outward, width);
        const auto rotation = glm::rotate(glm::mat4(1), yaw, glm::vec3(0, 1, 0));
        for (auto& draw : model.draws) draw.transform = rotation * draw.transform;
        return model;
    }
    Scene(bool outward = true, float width = 1, float yaw = 0)
        : model(geometry(outward, width, yaw)), physics(std::make_shared<viewer::PhysicsWorld>()),
          doors(viewer::prepareDoorPanels(model), physics), world(model, {}, &doors),
          rotation(glm::rotate(glm::mat4(1), yaw, glm::vec3(0, 1, 0))) {
        doors.setAngle(0, glm::radians(90.f));
    }
    glm::vec3 point(glm::vec3 local) const { return glm::vec3(rotation * glm::vec4(local, 1)); }
};

void streetAccess() {
    using viewer::DoorwayApproach;
    auto model = viewer::test::doorway();
    const glm::vec3 center(0, 1, 0), outward(0, 0, 1);
    auto slope = model;
    for (auto& vertex : slope.primitives.front().vertices) vertex.position.y = -2.5f;
    viewer::test::quad(slope, "ramp", {-1,0,0}, {-1,-2.5f,5}, {1,-2.5f,5}, {1,0,0});
    viewer::DoorLayer slopeDoors(viewer::prepareDoorPanels(slope), std::make_shared<viewer::PhysicsWorld>());
    const viewer::CollisionWorld incline(slope, {}, &slopeDoors);
    std::vector<glm::vec3> approach;
    require(viewer::streetDoorwayApproach(incline, center, outward, .09f, &approach) == DoorwayApproach::direct &&
            !approach.empty() && approach.back().z >= 5 && std::abs(approach.back().y + 2.5f) < .01f,
            "The street waypoint must reach the foot of a long front slope");
    require(viewer::streetDoorwayApproach(incline, center, outward, 3, &approach) == DoorwayApproach::blocked &&
            approach.empty(), "A balcony over the same ramp must not supply a street crossing");
    for (auto& vertex : model.primitives.front().vertices) vertex.position.y = -.6f;
    viewer::test::quad(model, "landing", {-.75f,0,0}, {-.75f,0,1.2f}, {.75f,0,1.2f}, {.75f,0,0});
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), std::make_shared<viewer::PhysicsWorld>());
    const viewer::CollisionWorld drop(model, {}, &doors);
    require(viewer::streetDoorwayApproach(drop, center, outward, 0) == DoorwayApproach::blocked,
            "An unsupported drop must not be used as a street approach");
    viewer::test::quad(model, "ramp", {-.75f,0,0}, {-2.75f,-.6f,0}, {-2.75f,-.6f,1.2f}, {-.75f,0,1.2f});
    doors.setAngle(0, glm::radians(90.f));
    const viewer::CollisionWorld world(model, {}, &doors);
    require(viewer::streetDoorwayApproach(world, center, outward, .09f, &approach) == DoorwayApproach::leftRamp &&
            approach.size() == 3 && approach.back().x < -2.75f && approach.back().z > 1.5f,
            "Use the supported ramp even when the panel ends above the landing");
    viewer::ZombieDoorwayGuidance guidance;
    const glm::vec3 target(0,0,-4);
    glm::vec3 feet(0,-.6f,2);
    for (int stage=0; stage<4; ++stage) {
        guidance.beginStep(.1f);
        const auto waypoint = guidance.destination(0, feet, target, world);
        require(waypoint.has_value(), "Lost the ramp reservation while turning onto the landing");
        if (stage == 0) require(waypoint->x < -2.75f && waypoint->z > 1.5f, "Approach must avoid the front edge");
        if (stage == 1) require(waypoint->x < -2.75f && waypoint->z < 1.f, "Turn at the foot of the ramp");
        if (stage == 2) require(std::abs(waypoint->x) < .01f && waypoint->z > 0, "Cross the landing before entering");
        if (stage == 3) require(waypoint->z < 0, "Finish crossing the panel");
        feet = *waypoint;
        if (stage == 2) feet.y = 0;
    }
    viewer::test::quad(model, "building_neighbor_walls", {-2,0,.03f}, {2,0,.03f}, {2,3,.03f}, {-2,3,.03f});
    const viewer::CollisionWorld shared(model, {}, &doors);
    require(viewer::streetDoorwayApproach(shared, center, outward, 0) == DoorwayApproach::blocked &&
            !guidance.destination(1, {0,0,1}, target, shared),
            "An open panel against another building's wall must not grant passage");
}

void queueAtReleasedDoor() {
    Scene scene;
    const glm::vec3 feet(0, 0, .5f), target(0, 0, -4);
    viewer::ZombieDoorwayGuidance zombies;
    viewer::DoorwayGuidance walkers(.3f, 1.8f);
    scene.doors.setAngle(0, glm::radians(45.f));
    require(!zombies.destination(0, feet, target, scene.world),
            "An intact half-open door must still follow the normal opening threshold");
    scene.doors.setRestraint(0, {.05f, true});
    require(!walkers.destination(0, feet, target, scene.world),
            "Walkers unable to push a door must wait for clearance");
    const auto first = zombies.destination(0, feet, target, scene.world);
    const auto next = zombies.destination(1, {.65f, 0, .5f}, target, scene.world);
    require(first && first->z < 0 && next && next->z > 1,
            "A loose panel needs one attacker in the opening and others yielding");
    scene.doors.setAngle(0, glm::radians(32.f));
    const auto rebound = zombies.destination(0, feet, target, scene.world);
    require(rebound && rebound->z < 0, "A small rebound must not strand the entire queue outside");
    scene.doors.setAngle(0, 0);
    require(!zombies.destination(0, feet, target, scene.world),
            "A closed loose door must return to the ordinary attack approach");
    zombies.reset();
    scene.doors.setAngle(0, glm::radians(20.f));
    for (int step = 0; step < 100; ++step) {
        if (step == 50) scene.doors.setAngle(0, glm::radians(25.f));
        zombies.beginStep(.1f);
        require(!zombies.destination(0, feet, target, scene.world),
                "A crowd making progress against a barricade must keep pushing together");
    }
    bool reserved = false;
    for (int step = 0; step < 40; ++step) {
        zombies.beginStep(.1f);
        const auto next = zombies.destination(0, feet, target, scene.world);
        reserved |= next && next->z < 0;
    }
    require(reserved, "A stalled partly open door must give a single attacker room to reposition");
}

void eligibilityAndLifecycle() {
    Scene scene;
    viewer::ZombieDoorwayGuidance guidance;
    const glm::vec3 target(0, 0, -8);
    guidance.beginStep(1.f / 60);
    const auto owner = guidance.destination(0, {0, 0, .5f}, target, scene.world);
    const auto waiter = guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    require(owner && owner->z < 0 && waiter && waiter->z > 1 && waiter->x > .7f,
            "An aligned winner must cross while a side-by-side follower backs away from the opening");
    guidance.erase(0);
    const auto promoted = guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    require(promoted && std::abs(promoted->x) < 1e-5f,
            "Removing the winner must immediately release its passage reservation");

    guidance.reset();
    guidance.beginStep(1.f / 60);
    guidance.destination(0, {0, 0, .5f}, target, scene.world);
    guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    for (int step = 0; step < 2; ++step) {
        guidance.beginStep(1.f / 60);
        guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    }
    const auto staleRelease = guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    require(staleRelease && std::abs(staleRelease->x) < 1e-5f,
            "A winner that stops requesting movement must not leave a stale reservation");

    guidance.reset();
    bool yielded = false;
    for (int step = 0; step < 150; ++step) {
        guidance.beginStep(1.f / 60);
        const auto blocked = guidance.destination(0, {0, 0, .5f}, target, scene.world);
        const auto next = guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
        yielded = yielded || (blocked && std::abs(blocked->x) > .5f && next && std::abs(next->x) < 1e-5f);
    }
    require(yielded, "A stalled reservation must yield to another waiting actor");
    require(!guidance.destination(0, {0, 0, .5f}, {0, 0, 8}, scene.world),
            "Changing the remembered goal to the same side must cancel doorway guidance");
    scene.doors.setAngle(0, 0);
    const auto closing = guidance.destination(1, {.7f, 0, .5f}, target, scene.world);
    require(closing && closing->z > 1.5f && std::abs(closing->x) > .7f,
            "A closing door must release passage priority and keep its queue outside the swing");
    scene.doors.setAngle(0, glm::radians(90.f));
    require(!guidance.destination(2, {0, 3, .5f}, {0, 3, -8}, scene.world),
            "An opening on another floor must not attract a pursuer");
    require(!guidance.destination(2, {3, 0, .5f}, {3, 0, -8}, scene.world),
            "Nearby doors must not redirect unrelated approaches through solid wall sections");
    Scene narrow(true, .6f);
    require(!guidance.destination(2, {0, 0, .5f}, target, narrow.world),
            "A door narrower than the body and wall clearances must not admit a passage request");
    require(!guidance.destination(2, {0, 0, .5f}, {0, 0, std::numeric_limits<float>::quiet_NaN()}, scene.world),
            "An invalid remembered target must not acquire a valid doorway waypoint");
}

std::vector<glm::vec3> sideBySide(bool outward, float yaw, bool reversePool) {
    Scene scene(outward, 1.f, yaw);
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    viewer::ZombieLayer layer;
    layer.assets.emplace_back();
    const auto target = scene.point({.3f, 0, -60});
    for (int row = 0; row < 3; ++row) for (const float x : {-.35f, .35f}) {
        viewer::ZombieInstance instance;
        const auto feet = scene.point({x, 0, 1.4f + row * .75f});
        instance.restRoot = glm::rotate(glm::translate(glm::mat4(1), feet), yaw + glm::radians(180.f), {0, 1, 0});
        instance.transform = instance.restTransform = instance.restRoot;
        layer.instances.push_back(instance);
    }
    for (std::size_t index = 0; index < layer.instances.size(); ++index) {
        const auto id = reversePool ? layer.instances.size() - 1 - index : index;
        auto& behavior = layer.behaviors.create(id, 0, glm::vec3(layer.instances[id].restRoot[3]));
        behavior.state = viewer::ZombieState::chasing;
        behavior.target = target;
    }
    layer.rebuildSpatialIndex();
    constexpr float dt = 1.f / 60;
    std::vector<glm::vec3> replay;
    std::size_t entered = 0;
    for (int step = 0; step < 900 && entered < layer.instances.size(); ++step) {
        std::vector<glm::vec3> previous;
        for (const auto& instance : layer.instances) previous.emplace_back(instance.restRoot[3]);
        clock.advance(dt);
        // Suspend perception so only the remembered goal drives movement.
        layer.chase(dt, scene.point({300, 0, 300}), scene.world);
        require(layer.behaviorStats().sightRays == 0 && layer.behaviorStats().attackRays == 0,
                "Doorway guidance must not introduce sight rays or track a distant player's position");
        entered = 0;
        for (std::size_t id = 0; id < layer.instances.size(); ++id) {
            const auto feet = glm::vec3(layer.instances[id].restRoot[3]);
            const auto local = glm::vec3(glm::inverse(scene.rotation) * glm::vec4(feet, 1));
            entered += local.z < -1.5f;
            replay.push_back(feet);
            require(glm::length(feet - previous[id]) <= 3 * dt + .0002f,
                    "Queue yielding and passage must preserve the running speed limit");
            const auto* behavior = layer.behaviors.find(id);
            const auto expected = clock.seconds() < 3 ? viewer::ZombieState::chasing : viewer::ZombieState::investigating;
            require(behavior && behavior->target == target && behavior->state == expected,
                    "Doorway waypoints must preserve the goal and the ordinary pursuit timeout");
            for (const auto& contact : scene.world.contacts(feet, .3f, 1.8f, 0, .05f))
                require(contact.terrainSupport || contact.depth <= .001f || contact.normal.y > .7f,
                        "Doorway guidance must not pass through a panel or jamb");
            for (std::size_t other = 0; other < id; ++other)
                require(glm::length(feet - glm::vec3(layer.instances[other].restRoot[3])) >= .5998f,
                        "Side-by-side followers must yield without overlapping each other");
        }
    }
    std::cout << "Doorway side-by-side: outward=" << outward << ", yaw=" << yaw << ", entered=" << entered << "/6\n";
    if (entered != layer.instances.size()) {
        for (const auto& instance : layer.instances) {
            const auto local = glm::vec3(glm::inverse(scene.rotation) * instance.restRoot[3]);
            std::cout << "  position " << local.x << ", " << local.y << ", " << local.z << '\n';
        }
    }
    require(entered == layer.instances.size(), "All side-by-side pursuers must clear a fully open doorway");
    return replay;
}

void arrivalUsesOriginalTarget() {
    Scene scene;
    viewer::ZombieCrowd crowd;
    crowd.reset(1);
    viewer::ZombieInstance instance;
    instance.restRoot = glm::translate(glm::mat4(1), {0, 0, .5f});
    instance.transform = instance.restTransform = instance.restRoot;
    const viewer::AnimatedModel asset;
    const glm::vec3 target(0, 0, -.2f);
    bool arrived = false;
    for (int step = 0; step < 120 && !arrived; ++step) {
        crowd.beginStep(1.f / 60);
        crowd.update(0, glm::vec3(instance.restRoot[3]));
        arrived = viewer::moveZombieToward(instance, asset, target, 3, 1.f / 60, scene.world, 0, &crowd, 0);
        if (arrived)
            require(glm::length(glm::vec3(instance.restRoot[3]) - target) < 1e-4f,
                    "Reaching a doorway hint must never report arrival at the remembered target");
    }
    require(arrived && glm::length(glm::vec3(instance.restRoot[3]) - target) < 1e-4f,
            "An exit hint must not overshoot a remembered goal just beyond the threshold");
}

void gridRelocationAndRemoval() {
    Scene scene;
    viewer::ZombieCrowd crowd;
    crowd.reset(2);
    crowd.beginStep(1.f / 60);
    crowd.update(0, {0, 0, .5f});
    crowd.update(1, {.7f, 0, .5f});
    const glm::vec3 target(0, 0, -8);
    crowd.doorwayDestination(0, target, scene.world);
    crowd.doorwayDestination(1, target, scene.world);
    crowd.update(0, {0, 0, -.2f}); // Cross both the door plane and the grid-cell boundary.
    const auto crossing = crowd.doorwayDestination(0, target, scene.world);
    require(crossing && crossing->z < -.8f,
            "Grid relocation must retain the winner's entry side until its body clears the door");
    auto copied = crowd;
    crowd.erase(0);
    const auto next = crowd.doorwayDestination(1, target, scene.world);
    const auto stillWaiting = copied.doorwayDestination(1, target, scene.world);
    require(next && std::abs(next->x) < 1e-5f && stillWaiting && stillWaiting->x > .7f,
            "Body removal must release passage immediately without changing a copied crowd's reservation");
}
}

int main() {
    try {
        streetAccess();
        queueAtReleasedDoor();
        eligibilityAndLifecycle();
        arrivalUsesOriginalTarget();
        gridRelocationAndRemoval();
        for (const bool outward : {true, false}) for (const float yaw : {0.f, .73f}) {
            const auto first = sideBySide(outward, yaw, false);
            require(first == sideBySide(outward, yaw, true),
                    "Doorway passage must replay independently of behavior-pool insertion order");
        }
        std::cout << "Zombie doorway guidance tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Zombie doorway guidance failed: " << error.what() << '\n';
        return 1;
    }
}
