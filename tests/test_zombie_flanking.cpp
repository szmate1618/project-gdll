#include "zombie_flanking.hpp"
#include "zombie_layer.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Model scene(bool wall = false) {
    viewer::Model model;
    const auto quad = [&](const char* name, std::initializer_list<glm::vec3> points) {
        viewer::Primitive p;
        for (const auto point : points) { viewer::Vertex v; v.position = point; p.vertices.push_back(v); }
        p.indices = {0, 1, 2, 0, 2, 3};
        model.draws.push_back({model.primitives.size(), glm::mat4(1), name});
        model.primitives.push_back(std::move(p));
    };
    quad("terrain", {{-30, 0, -30}, {-30, 0, 30}, {30, 0, 30}, {30, 0, -30}});
    if (wall) quad("building_test_walls", {{1, 0, -20}, {1, 3, -20}, {1, 3, 20}, {1, 0, 20}});
    return model;
}

viewer::ZombieBehavior pursuer(std::size_t id = 0) {
    viewer::ZombieBehavior behavior;
    behavior.zombie = id;
    behavior.state = viewer::ZombieState::chasing;
    behavior.sight = viewer::ZombieSight::full;
    return behavior;
}

void decisionsAndLifetime() {
    const viewer::CollisionWorld clear(scene()), walls(scene(true));
    viewer::ZombieInstance zombie;
    zombie.restRoot = glm::translate(glm::mat4(1), {0, 0, -3});
    std::size_t selected = 0, left = 0, right = 0;
    for (std::size_t id = 0; id < 96; ++id) {
        auto a = pursuer(id), b = pursuer(id);
        for (int tick = 0; tick < 40; ++tick) {
            const auto first = viewer::zombieFlankDestination(a, zombie, clear, 1.f / 60, tick / 60.);
            const auto replay = viewer::zombieFlankDestination(b, zombie, clear, 1.f / 60, tick / 60.);
            require(first == replay, "Flank selection and side must be repeatable");
        }
        selected += a.flanking.side != 0;
        left += a.flanking.side < 0;
        right += a.flanking.side > 0;
        require(a.state == viewer::ZombieState::chasing && a.target == glm::vec3(0),
            "A flank must retain the chase state and remembered target");
    }
    require(selected > 15 && selected < 50 && left > 5 && right > 5,
        "Only some congested zombies should flank, with both sides represented");

    auto behavior = pursuer();
    for (int tick = 0; tick < 40; ++tick)
        viewer::zombieFlankDestination(behavior, zombie, clear, 1.f / 60, tick / 60.);
    require(behavior.flanking.side != 0, "Lifetime fixture must select a flank");
    const auto goal = viewer::zombieFlankDestination(behavior, zombie, clear, .01f, .7);
    behavior.sight = viewer::ZombieSight::none;
    require(viewer::zombieFlankDestination(behavior, zombie, clear, .01f, .8) == goal,
        "Turning away must finish the brief flank around the last seen position");
    require(!viewer::zombieFlankDestination(behavior, zombie, clear, .01f, 3.5) && !behavior.flanking.side,
        "An unfinished flank must time out instead of orbiting indefinitely");
    require(!viewer::zombieFlankDestination(behavior, zombie, clear, .01f, 3.6),
        "Flanking must respect its retry cooldown");

    for (int mode = 0; mode < 7; ++mode) {
        auto direct = pursuer();
        zombie.locomotionVelocity = mode == 0 ? glm::vec3(0, 0, 3) : glm::vec3(0);
        if (mode == 1) direct.state = viewer::ZombieState::investigating;
        if (mode == 2) direct.sight = viewer::ZombieSight::none;
        if (mode == 3) direct.lunge.phase = viewer::ZombieLunge::Phase::windup;
        if (mode == 4) direct.target.y = 2;
        if (mode == 5) direct.target.z = 10;
        for (int tick = 0; tick < 60; ++tick)
            require(!viewer::zombieFlankDestination(direct, zombie, mode == 6 ? walls : clear,
                                                   1.f / 60, tick / 60.),
                "Uncongested, investigating, unseen, attacking, other-floor, distant or confined zombies must stay direct");
    }
    zombie.locomotionVelocity = glm::vec3(0);
    for (int mode = 0; mode < 3; ++mode) {
        auto active = pursuer();
        for (int tick = 0; tick < 40; ++tick)
            viewer::zombieFlankDestination(active, zombie, clear, 1.f / 60, tick / 60.);
        require(active.flanking.side != 0, "Cancellation fixture must begin a flank");
        if (mode == 0) active.target.x = 4;
        if (mode == 1) {
            const float angle = glm::radians(110.f) * float(active.flanking.side);
            zombie.restRoot = glm::translate(glm::mat4(1), {3 * std::sin(angle), 0, -3 * std::cos(angle)});
        }
        require(!viewer::zombieFlankDestination(active, zombie, mode == 2 ? walls : clear, .01f, .8) &&
                !active.flanking.side,
            "Target displacement, reaching the side or nearby walls must release the flank");
        zombie.restRoot = glm::translate(glm::mat4(1), {0, 0, -3});
    }
}

void crowdedApproach() {
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    const viewer::CollisionWorld world(scene());
    viewer::ZombieLayer layer;
    layer.assets.emplace_back();
    layer.setPerceptionStaggering(false);
    const auto add = [&](glm::vec3 feet, bool front) {
        const auto id = layer.instances.size();
        viewer::ZombieInstance instance;
        const float yaw = std::atan2(-feet.x, -feet.z);
        instance.restRoot = glm::rotate(glm::translate(glm::mat4(1), feet), yaw, {0, 1, 0});
        instance.transform = instance.restTransform = instance.restRoot;
        layer.instances.push_back(instance);
        auto& behavior = layer.behaviors.create(id, 0, feet);
        behavior.state = front ? viewer::ZombieState::midnight : viewer::ZombieState::chasing;
        behavior.sight = viewer::ZombieSight::full;
        behavior.lunge.nextAttackSeconds = 1000; // Observe approach positions without attack root lunges.
    };
    for (int i = 0; i < 6; ++i) {
        const float angle = glm::radians(-87.5f + 35.f * float(i));
        add({1.1f * std::sin(angle), 0, -1.1f * std::cos(angle)}, true);
    }
    for (int row = 0; row < 12; ++row) add({0, 0, -2.f - .65f * float(row)}, false);
    bool flanked = false, reachedRear = false;
    for (int tick = 0; tick < 900; ++tick) {
        std::vector<glm::vec3> before;
        for (const auto& instance : layer.instances) before.emplace_back(instance.restRoot[3]);
        clock.advance(1.0 / 60);
        layer.updateBehavior(1.f / 60, {{0, 0, 0}}, world);
        for (std::size_t id = 6; id < layer.instances.size(); ++id) {
            const auto feet = glm::vec3(layer.instances[id].restRoot[3]);
            const auto delta = feet - before[id];
            require(glm::length(delta) <= .0501f, "Flanking must retain the running speed cap");
            const auto* behavior = layer.behaviors.find(id);
            flanked |= behavior && behavior->flanking.side;
            reachedRear |= feet.z > .25f && glm::length(feet) < 1.25f;
            for (std::size_t other = 0; other < id; ++other)
                require(glm::distance(feet, glm::vec3(layer.instances[other].restRoot[3])) >= .5999f,
                    "Flanking must preserve body clearance throughout the approach");
        }
    }
    require(flanked && reachedRear, "A congested queue must produce flankers that close in beyond the front row");
}
}

int main() {
    try {
        decisionsAndLifetime();
        crowdedApproach();
        std::cout << "Zombie flanking decisions, limits and crowded approach passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
