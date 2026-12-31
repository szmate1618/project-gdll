#include "zombie_perception.hpp"
#include "zombie_layer.hpp"
#include "player_rig.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void schedules() {
    require(viewer::zombiePerceptionPeriod(100) == 0.1 && viewer::zombiePerceptionPeriod(100.01) == 0.2 &&
            viewer::zombiePerceptionPeriod(900) == 0.2 && viewer::zombiePerceptionPeriod(900.01) == 1,
            "Distance bands include exactly 10 and 30 meters");
    viewer::ZombiePerceptionClock clock;
    require(clock.due(0, 100, 0), "New behavior observes immediately");
    require(!clock.due(0.099, 100, 0) && clock.due(0.1, 100, 0) && !clock.due(0.1, 100, 0),
            "Near perception runs at 10 Hz without repeated same-time observations");
    require(!clock.due(0.199, 100, 0) && clock.due(0.2, 100, 0), "Near cadence remains stable");
    viewer::ZombiePerceptionClock middle;
    require(middle.due(0, 400, 0) && !middle.due(0.199, 400, 0) && middle.due(0.2, 400, 0), "Middle band is 5 Hz");
    viewer::ZombiePerceptionClock far;
    require(far.due(0, 1600, 0) && !far.due(0.999, 1600, 0) && far.due(1, 1600, 0), "Far band is 1 Hz");
    viewer::ZombiePerceptionClock entering;
    require(entering.due(0, 1600, 0) && !entering.due(0.05, 25, 0) && entering.due(0.1, 25, 0),
            "Moving closer shortens a previously distant deadline");
    require(entering.due(5.43, 25, 0) && !entering.due(5.43, 25, 0), "A long frame runs one observation without catch-up bursts");

    std::vector<viewer::ZombiePerceptionClock> crowd(1000);
    for (std::size_t id = 0; id < crowd.size(); ++id) crowd[id].due(0, 1600, id);
    std::size_t total = 0, maximum = 0;
    for (int step = 1; step <= 100; ++step) {
        std::size_t due = 0;
        for (std::size_t id = 0; id < crowd.size(); ++id) due += crowd[id].due(step * 0.01, 1600, id);
        maximum = std::max(maximum, due);
        total += due;
    }
    require(total == 1000 && maximum < 50, "Stable-ID staggering distributes one observation per zombie across the second");
    viewer::ZombiePerceptionClock first, second;
    first.due(0, 400, 57); second.due(0, 400, 57);
    require(first.nextSeconds == second.nextSeconds, "Schedules are deterministic and independent of pool slot order");
}

void sightClassification() {
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::ZombieInstance zombie;
    std::size_t rays = 0;
    require(viewer::sampleZombieSight(zombie, {{0, 0, -10}}, world, rays) == viewer::ZombieSight::none && rays == 0,
            "Outside-FOV observations cast no rays");
    require(viewer::sampleZombieSight(zombie, {{0, 0, 10}}, world, rays) == viewer::ZombieSight::full && rays == 3,
            "Full visibility requires all three clear rays");
    rays = 0;
    require(viewer::sampleZombieSight(zombie, {{0, 0, 10}}, world, rays, true) == viewer::ZombieSight::partial && rays == 1,
            "Attack checks can stop at the first clear ray");
    viewer::Model model;
    viewer::Primitive wall;
    for (const auto point : {glm::vec3(-20, 0, 5), glm::vec3(20, 0, 5), glm::vec3(20, 1.5f, 5), glm::vec3(-20, 1.5f, 5)}) {
        viewer::Vertex vertex;
        vertex.position = point;
        wall.vertices.push_back(vertex);
    }
    wall.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(wall);
    model.draws.push_back({0, glm::mat4(1), "wall"});
    const viewer::CollisionWorld partial(model);
    rays = 0;
    require(viewer::sampleZombieSight(zombie, {{0, 0, 10}}, partial, rays) == viewer::ZombieSight::partial && rays == 2,
            "One clear and one blocked ray classify partial sight without the third query");
    model.primitives[0].vertices[2].position.y = 2;
    model.primitives[0].vertices[3].position.y = 2;
    const viewer::CollisionWorld occluded(model);
    rays = 0;
    require(viewer::sampleZombieSight(zombie, {{0, 0, 10}}, occluded, rays) == viewer::ZombieSight::none && rays == 3,
            "Fully occluded sight checks all three points before rejecting visibility");
    // Tall cover ends just before the peeking head. The neutral body remains hidden.
    for (auto& vertex : model.primitives[0].vertices) {
        if (vertex.position.x > 0) vertex.position.x = .15f;
        if (vertex.position.y > 0) vertex.position.y = 3;
    }
    const viewer::CollisionWorld corner(model);
    viewer::ZombiePlayer player{{0,0,10}};
    rays = 0;
    require(viewer::sampleZombieSight(zombie,player,corner,rays) == viewer::ZombieSight::none,
        "Neutral player must remain hidden behind tall cover");
    player.leanOffset = {.35f,-.094f,0};
    rays = 0;
    require(viewer::sampleZombieSight(zombie,player,corner,rays) == viewer::ZombieSight::partial,
        "A leaned head must be partly visible while the lower body remains covered");
    for (auto& vertex : model.primitives[0].vertices)
        if (vertex.position.x > 0) vertex.position.x = .19f;
    const viewer::CollisionWorld shoulderOnly(model);
    rays = 0;
    require(viewer::sampleZombieSight(zombie,player,shoulderOnly,rays) == viewer::ZombieSight::partial && rays == 4,
        "An exposed shoulder must be visible even when the head ray remains blocked");
    player.leanOffset = {};
    rays = 0;
    require(viewer::sampleZombieSight(zombie,player,corner,rays) == viewer::ZombieSight::none,
        "Releasing the lean must restore cover occlusion");

    viewer::PlayerSightPoints rig;
    rig.points = {{{0,1.7f,10}, {0,1.3f,10}, {0,1,10}, {-.2f,1.4f,10},
                   {.4f,1.4f,10}, {-.1f,.5f,10}, {.1f,.5f,10}}};
    player.rigSight = &rig;
    const auto observe = [&](const viewer::CollisionWorld& scene, float distance, bool pursuing = false) {
        rays = 0;
        // Move the observer back to exercise the distance bands with the same cover.
        zombie.restRoot[3].z = 10 - distance;
        return viewer::observeZombiePlayer(zombie, player, scene, distance * distance, pursuing, rays);
    };
    require(observe(world, 20).sight == viewer::ZombieSight::full && rays == 3,
            "Clear central rig points must skip all four detail rays");
    const auto shoulder = observe(corner, 30);
    require(shoulder.clear == 1 && shoulder.sight == viewer::ZombieSight::partial && rays == 7 &&
            !shoulder.reliable(900), "A lone shoulder at 30 m draws attention without giving a position");
    rig.points[6].x = .35f;
    const auto side = observe(corner, 30);
    require(side.clear == 2 && side.reliable(900) && rays == 7,
            "A knee and shoulder together are reliable partial evidence even with all central points blocked");
    require(observe(corner, 31).sight == viewer::ZombieSight::none && rays == 3,
            "Distant cover must not trigger detail rays");
    require(observe(world, 50).clear == 3 && rays == 3 && observe(world, 51).clear == 0 && rays == 0,
            "New recognition stops beyond 50 m before casting rays");
    require(observe(world, 51, true).clear == 3 && rays == 3, "The same chase can track beyond 50 m");
}

void awareness() {
    using viewer::ZombieSight;
    const viewer::ZombieObservation full{ZombieSight::full, 3}, pair{ZombieSight::partial, 2};
    viewer::ZombieAwareness near;
    near.observe(full, 144, 0, false);
    require(near.recognized(), "A full view at 12 m is immediate");
    viewer::ZombieAwareness middle;
    for (int step = 0; step <= 10; ++step) middle.observe(pair, 400, step * .2, false);
    require(middle.investigating() && !middle.recognized(), "Two exposed points take time to identify");
    auto hidden = middle, glimpse = middle;
    hidden.observe({}, 400, 2.2, false);
    glimpse.observe({ZombieSight::partial, 1}, 400, 2.2, false);
    require(glimpse.level >= hidden.level && glimpse.level < middle.level,
            "A glimpse should let evidence fade no faster than a complete miss");
    for (int step = 11; step <= 15; ++step) middle.observe(pair, 400, step * .2, false);
    require(middle.recognized(), "Sustained reliable partial sight at 20 m can start a chase");

    viewer::ZombieAwareness far;
    for (int step = 0; step <= 6; ++step) far.observe(pair, 1600, step, false);
    require(far.investigating() && !far.recognized(), "Distant partial views can suggest a location");
    far.observe(full, 1600, 7, false);
    require(!far.recognized(), "One full distant sighting cannot confirm a partial silhouette");
    far.observe({}, 1600, 8, false);
    far.observe(full, 1600, 9, false);
    require(!far.recognized(), "A miss must break distant confirmation");
    far.observe(full, 1600, 10, false);
    require(far.recognized(), "Consecutive full views confirm an accumulated suspicion");
    viewer::ZombieAwareness edge;
    for (int step = 0; step <= 3; ++step) edge.observe(full, 2500, step, false);
    require(edge.investigating() && !edge.recognized(), "An exposed player at 50 m takes over three seconds to recognize");
    edge.observe(full, 2500, 4, false);
    require(edge.recognized(), "Steady full sight at the acquisition boundary must eventually trigger pursuit");
    viewer::ZombieAwareness stalled;
    stalled.observe(full, 400, 0, false);
    stalled.observe(full, 400, 10, false);
    require(!stalled.investigating(), "A long simulation stall cannot stand in for repeated exposure");
}
}

int main() {
    try { schedules(); sightClassification(); awareness(); std::cout << "Zombie perception tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
