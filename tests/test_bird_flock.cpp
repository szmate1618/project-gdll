#include "boid/bird_flock.hpp"
#include "boid/dive.hpp"
#include "boid/dive_feedback.hpp"
#include "collision_world.hpp"
#include "player_fighting.hpp"
#include "fps_controller.hpp"
#include "physics_world.hpp"
#include "tree_layer.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void triangle(viewer::Primitive& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto point : {a, b, c}) {
        viewer::Vertex vertex;
        vertex.position = point;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
}

void quad(viewer::Primitive& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d) {
    triangle(mesh, a, b, c);
    triangle(mesh, a, c, d);
}

viewer::Model buildingScene() {
    viewer::Model scene;
    viewer::Primitive mesh;
    const glm::vec3 a(-4, 0, -4), b(-4, 0, 4), c(4, 0, 4), d(4, 0, -4), up(0, 12, 0);
    quad(mesh, a, d, c, b);
    quad(mesh, a + up, b + up, c + up, d + up);
    quad(mesh, a, a + up, d + up, d);
    quad(mesh, b, c, c + up, b + up);
    quad(mesh, a, b, b + up, a + up);
    quad(mesh, d, d + up, c + up, c);
    scene.primitives.push_back(std::move(mesh));
    scene.draws.push_back({0, glm::mat4(1), "building_flight_test_walls"});
    scene.boundsMin = {-120, 0, -120};
    scene.boundsMax = {120, 80, 120};
    return scene;
}

void sweptContacts() {
    viewer::BirdFlockPlayer player;
    require(viewer::birdHitsPlayer({-5, 1, 0}, {5, 1, 0}, player),
            "A fast bird crossing the body must hit even when both frame endpoints are outside");
    require(!viewer::birdHitsPlayer({-5, 1, .46f}, {5, 1, .46f}, player),
            "A parallel near miss must not damage the player");
    require(viewer::birdHitsPlayer({0, .9f, 0}, {0, .9f, 0}, player),
            "Stationary overlap must count without a nonzero segment direction");
    require(viewer::birdHitsPlayer({-1, -.1f, 0}, {1, -.1f, 0}, player) &&
            !viewer::birdHitsPlayer({-1, -.16f, 0}, {1, -.16f, 0}, player),
            "The lower rounded capsule must include bird radius without extending indefinitely below the feet");
    require(viewer::birdHitsPlayer({-1, 1.9f, 0}, {1, 1.9f, 0}, player) &&
            !viewer::birdHitsPlayer({-1, 1.96f, 0}, {1, 1.96f, 0}, player),
            "The upper endcap must stop at the player's head plus bird radius");
    auto ducking = player;
    ducking.height = .8f;
    require(!viewer::birdHitsPlayer({-5, 1.2f, 0}, {5, 1.2f, 0}, ducking) &&
            viewer::birdHitsPlayer({-5, 1.2f, 0}, {5, 1.2f, 0}, player),
            "Ducking must let a head-height pass miss the reduced body capsule");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    require(!viewer::birdHitsPlayer({nan, 1, 0}, {0, 1, 0}, player),
            "Invalid bird coordinates must never report a collision");
}

void proneBoxContacts() {
    viewer::BirdFlockPlayer player{{0, 0, .3f}, .45f, .225f, true};
    player.collisionBox = viewer::CollisionBox{{0, .225f, 0}, {.3f, .225f, .5f}};
    require(viewer::birdHitsPlayer({-2, .225f, -.4f}, {2, .225f, -.4f}, player),
            "A fast bird must hit the prone torso behind the eye anchor");
    auto capsule = player; capsule.collisionBox.reset();
    require(!viewer::birdHitsPlayer({-2, .225f, -.4f}, {2, .225f, -.4f}, capsule),
            "The torso contact fixture must miss a capsule confined to the eye anchor");
    require(!viewer::birdHitsPlayer({-2, .60f, 0}, {2, .60f, 0}, player),
            "Birds above the prone head plus bird radius must miss");
    require(viewer::birdHitsPlayer({-2, .59f, 0}, {2, .59f, 0}, player),
            "A bird tangent to the top of the prone box must count as a contact");
    require(viewer::birdHitsPlayer({-2, .45f, 0}, {2, .45f, 0}, player, 0) &&
            !viewer::birdHitsPlayer({-2, .46f, 0}, {2, .46f, 0}, player, 0),
            "Point-sized bird queries must preserve box tangency and reject overhead misses");
    player.collisionBox->rotation = glm::angleAxis(glm::radians(90.f), glm::vec3(0, 1, 0));
    require(viewer::birdHitsPlayer({.45f, .225f, -2}, {.45f, .225f, 2}, player) &&
            !viewer::birdHitsPlayer({-2, .225f, .45f}, {2, .225f, .45f}, player),
            "Prone bird contacts must follow body-box orientation");
}

void flightSpace() {
    const auto scene = buildingScene();
    const viewer::CollisionWorld world(scene);
    viewer::TreeLayer trees;
    viewer::TreeInstance tree;
    tree.boundsMin = {12, 0, -4};
    tree.boundsMax = {20, 18, 4};
    tree.collidable = false; // Foliage still blocks birds without a walking trunk.
    trees.instances.push_back(tree);
    const viewer::BirdFlightSpace space(world, &trees);
    require(!space.clearPoint({0, 5, 0}) && space.clearPoint({0, 14, 0}),
            "A target inside a building must be rejected while clear air above the roof remains usable");
    require(!space.clearPoint({16, 10, 0}) && space.clearPoint({16, 20, 0}),
            "Targets must avoid canopy volume as well as building geometry");
    require(!space.clearSegment({8, 10, 0}, {24, 10, 0}) &&
            space.clearSegment({8, 20, 0}, {24, 20, 0}),
            "Flight corridors must reject canopy crossings and allow routes above the crown");
    require(!space.lineOfSight({8, 10, 0}, {24, 10, 0}) &&
            space.lineOfSight({8, 20, 0}, {24, 20, 0}),
            "The single sight ray must include canopy occlusion without relying on trunk colliders");
    require(!space.clearSegment({-8, 5, 0}, {8, 5, 0}),
            "A pair of clear endpoints must not permit a route through a building");
    trees.instances.clear();
    require(!space.clearPoint({16, 10, 0}),
            "The static flight-space index must retain copied canopy bounds independently of its source layer");

    viewer::Model elevatedTerrain;
    viewer::Primitive ground;
    quad(ground, {-20, 10, -20}, {-20, 10, 20}, {20, 10, 20}, {20, 10, -20});
    elevatedTerrain.primitives.push_back(std::move(ground));
    elevatedTerrain.draws.push_back({0, glm::mat4(1), "terrain"});
    const viewer::CollisionWorld raisedWorld(elevatedTerrain);
    const viewer::BirdFlightSpace raisedSpace(raisedWorld, nullptr);
    require(!raisedSpace.clearPoint({0, 5, 0}) && raisedSpace.clearPoint({0, 12, 0}),
            "Targets below an open terrain sheet must be rejected even without touching its triangles");
    require(raisedSpace.clearPoint({30, 5, 0}),
            "Finite terrain must not reject clear air outside its actual footprint");
}

void deterministicMotionAndBudget() {
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::BirdFlockSettings settings;
    settings.flockCount = 3;
    settings.birdsPerFlock = 32;
    viewer::BirdFlocks first(world, nullptr, {-120, 0, -120}, {120, 80, 120}, {0, 15, 0}, settings);
    viewer::BirdFlocks second(world, nullptr, {-120, 0, -120}, {120, 80, 120}, {0, 15, 0}, settings);
    require(first.birds().size() == 96 && first.flocks().size() == 3,
            "An open world must create the requested fixed flock population");
    const auto* storage = first.birds().data();
    const auto original = first.birds().front().position;
    viewer::BirdFlockPlayer player;
    player.feet = {0, 12, 0};
    for (int tick = 0; tick < 600; ++tick) {
        const auto firstHits = first.update(1.f / 60, player);
        const auto secondHits = second.update(1.f / 60, player);
        require(firstHits == secondHits && first.stats().sightChecks <= 1,
                "Each update may inspect at most one random bird globally regardless of flock size");
        require(first.birds().data() == storage && first.birds().size() == 96,
                "Steady-state movement must retain fixed population storage");
        for (std::size_t bird = 0; bird < first.birds().size(); ++bird) {
            const auto& a = first.birds()[bird];
            const auto& b = second.birds()[bird];
            require(finite(a.position) && finite(a.velocity) && a.position == b.position && a.velocity == b.velocity,
                    "Matching seeds and timesteps must produce finite identical bird motion");
            require(glm::length(a.velocity) < 60,
                    "Flock steering must bound speed during pursuit and turns");
        }
    }
    require(glm::length(first.birds().front().position - original) > 1,
            "Wandering and attack simulation must actually advance the flock");
    const auto beforeInvalid = first.birds().front().position;
    for (const float dt : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                           std::numeric_limits<float>::quiet_NaN()}) {
        require(first.update(dt, player).empty() && first.stats().sightChecks == 0 &&
                first.birds().front().position == beforeInvalid,
                "Zero and invalid timesteps must preserve positions and perform no visibility work");
    }
    settings.flockCount = 0;
    viewer::BirdFlocks disabled(world, nullptr, {-10, 0, -10}, {10, 20, 10}, {0, 5, 0}, settings);
    require(disabled.birds().empty() && disabled.flocks().empty() && disabled.update(.02f, player).empty(),
            "A zero-flock configuration must have no simulation work or damage");
}

void waypointClearance() {
    const auto scene = buildingScene();
    const viewer::CollisionWorld world(scene);
    viewer::TreeLayer trees;
    viewer::TreeInstance tree;
    tree.boundsMin = {-22, 0, -22};
    tree.boundsMax = {-8, 60, 22};
    trees.instances.push_back(tree);
    const viewer::BirdFlightSpace space(world, &trees);
    viewer::BirdFlockSettings settings;
    settings.flockCount = 2;
    settings.birdsPerFlock = 24;
    viewer::BirdFlocks flocks(world, &trees, scene.boundsMin, scene.boundsMax, {-15, 12, 0}, settings);
    require(!flocks.birds().empty(), "Mixed buildings and trees must still allow flocks in nearby clear air");
    for (const auto& bird : flocks.birds())
        require(space.clearPoint(bird.position, .14f), "Every initial bird must spawn outside solid buildings and tree crowns");
    viewer::BirdFlockPlayer spectator;
    spectator.targetable = false;
    for (int tick = 0; tick < 900; ++tick) {
        require(flocks.update(1.f / 30, spectator).empty(),
                "Spectator cameras must not receive bird damage");
        for (const auto& flock : flocks.flocks())
            require(space.clearPoint(flock.target, .2f), "Every chosen wandering target must be outside buildings and canopy bounds");
    }
    tree.boundsMin = {-1000, -1000, -1000};
    tree.boundsMax = {1000, 1000, 1000};
    trees.instances.assign(1, tree);
    viewer::BirdFlocks blocked(world, &trees, {-10, 0, -10}, {10, 30, 10}, {0, 10, 0}, settings);
    require(blocked.birds().empty(), "An entirely blocked volume must finish bounded placement attempts without unsafe fallback birds");
}

enum class Dodge { stand, crouch, drop, sidestep, cover };

void committedAttackAndDamage(Dodge dodge, std::size_t count = 192) {
    using namespace viewer;
    Model scene;
    Primitive floor;
    quad(floor, {-30,0,-30}, {-30,0,30}, {30,0,30}, {30,0,-30});
    scene.primitives.push_back(std::move(floor));
    scene.draws.push_back({0,glm::mat4(1),"terrain"});
    CollisionWorld world(scene);
    BirdFlocks flocks(world, nullptr, {-120,0,-120}, {120,80,120}, {0,0,0}, {1,count});
    FPSController player;
    require(player.spawn({0,1.7f,0},world), "Dive fixture must spawn on ground");
    PlayerVitals vitals;
    PlayerBody body(std::make_shared<PhysicsWorld>(), 1.7f);
    BirdFeedback audio, bystander;
    int warning = 0, dive = 0, calls = 0, wings = 0, passes = 0;
    std::size_t checks = 0;
    float lastGain = 0;
    boid::Control locked;
    for (int tick = 0; tick < 600; ++tick) {
        // Allow 500 ms for delivery and reaction before pressing the real stance key.
        FPSInput input;
        input.toggleProne = dive == 30 && dodge == Dodge::drop;
        input.crouch = dive >= 30 && dodge == Dodge::crouch;
        player.update(1.f/60, input, world);
        if (dive == 30 && dodge == Dodge::sidestep) {
            const auto v = boid::toMeters(locked.attackDirection);
            player.teleport({-3.f*v.z,0,3.f*v.x});
        }
        if (dive == 30 && dodge == Dodge::cover) {
            // Close a barrier across the incoming flight after the route was cleared.
            const auto v = boid::toMeters(locked.attackDirection);
            const auto center = -1.5f * v;
            const glm::vec3 across(-v.z,0,v.x), up(0,3,0);
            Model cover;
            quad(cover.primitives.emplace_back(), center-across, center+across,
                 center+across+up, center-across+up);
            cover.draws.push_back({0,glm::mat4(1),"building_dive_wall"});
            world.setRuntimeGeometry(cover);
            const auto aim = boid::toMeters(locked.aim);
            require(!world.lineOfSight(aim-3.f*v,aim), "Late cover must block the incoming flight");
        }
        const BirdFlockPlayer target{player.feet(),player.bodyHeight(),player.bodyRadius(),true,player.collisionBox()};
        const auto hits = flocks.update(1.f/60, target);
        const auto& state = flocks.simulation().state();
        const auto& flock = state.flocks.front();
        const auto& c = flock.control;
        const boid::Divers divers(state.seed,flock);
        const auto view = -boid::toMeters(c.attackDirection);
        const auto alert = audio.update(state,1,target.feet,view,target.height);
        const auto other = bystander.update(state,2,target.feet,view,target.height);
        require(!other.sound && other.warning.empty(), "Bystanders must not receive target alerts");
        require(!audio.update(state,1,target.feet,view,target.height).sound, "Repeat render must not replay cues");
        if (alert.sound == AudioEffect::birdCall) ++calls;
        if (alert.sound == AudioEffect::birdWings) {
            require(alert.gain > lastGain, "Wingbeats must grow louder on approach");
            lastGain = alert.gain;
            ++wings;
        }
        if (alert.sound == AudioEffect::birdPass) ++passes;
        checks += flocks.stats().contactChecks;
        if (c.mode != BirdFlockMode::swooping)
            require(hits.empty() && !flocks.stats().contactChecks, "Only a dive can make contact");
        if (c.mode == BirdFlockMode::gathering) {
            ++warning;
            require(alert.warning.find("FRONT") != std::string::npos, "Warning must give relative bearing");
        } else if (c.mode == BirdFlockMode::swooping) {
            if (++dive == 1) {
                locked = c;
                require(alert.warning.find("[C]") != std::string::npos, "Show the dodge key at commitment");
                require(divers.count == std::min(count,std::size_t(6)), "Fixture must exercise the six-bird cap");
            }
            require(c.aim == locked.aim && c.exit == locked.exit && c.attackDirection == locked.attackDirection,
                    "Movement or a stance change must never redirect a committed pass");
            if (dive == boid::firstCrossing) {
                if (dodge == Dodge::drop)
                    require(player.collisionBox() && target.height < .46f && alert.warning.find("Stay low") != std::string::npos,
                            "The delayed drop must reach the real prone collider before impact");
                if (dodge == Dodge::sidestep) require(alert.warning.empty(), "Clear warning outside the corridor");
                for (std::size_t i = 0; i < count; ++i)
                    if (divers.lane(i) >= divers.count)
                        require(flocks.birds()[i].position.y > 5.f, "The rest of the flock must remain overhead");
            }
            for (const auto& hit : hits) {
                require(dive >= 88 && dive <= divers.lastCrossing()+2 && hit.point.y >= .9f && hit.point.y <= 1.4f,
                        "Contact must occur at the announced time and height");
            }
            receiveBirdHits(vitals,player,body,hits);
        } else if (c.mode == BirdFlockMode::recovering) {
            require(c.remainingTicks >= 1199 && c.remainingTicks < 1800 && alert.warning.empty(),
                    "A completed pass must give twenty to thirty seconds of recovery");
            break;
        }
    }
    require(warning == 90 && dive == boid::diveTicks && calls == 1 && wings > 3 && passes == 1,
            "Expected one warning, beat sequence, close pass and full recovery transition");
    require(checks > 0 && checks <= 6 * (2 * boid::levelTicks + 1), "Contact work must be bounded by the dive group");
    const auto hits = vitals.damageEvents();
    if (dodge == Dodge::stand) require(hits == std::min(count,std::size_t(5)), "Standing must take at most five contacts");
    else if (dodge == Dodge::crouch) require(hits > 0 && hits < 5, "Crouching must dodge the high lanes only");
    else require(!hits, "Prone, leaving the corridor or reaching cover must dodge the entire pass");
    require(std::abs(vitals.health() - (1.f - .01f * hits)) < 1e-5f && !vitals.bleeding() &&
            vitals.healthState().injuries().size() == (hits ? 1u : 0u), "One nonbleeding abrasion per pass");
}

void targetReservation() {
    using namespace viewer;
    const CollisionWorld world(Model{});
    BirdFlocks flocks(world,nullptr,{-120,0,-120},{120,80,120},{0,0,0},{6,16});
    BirdFlockPlayer player;
    player.id = 42; player.height = .45f;
    player.collisionBox = CollisionBox{{0,.225f,0}, {.3f,.225f,.5f}};
    for (int tick = 0; tick < 250; ++tick) {
        flocks.step({player});
        require(!flocks.stats().sightChecks, "Already prone players must be ignored");
    }
    auto other = player;
    other.id = 71;
    player.height = 1.8f;
    player.collisionBox.reset();
    bool reserved = false, recovering = false, released = false;
    int hits = 0;
    for (int tick = 0; tick < 3000 && !released; ++tick) {
        const auto contacts = tick%2 ? flocks.step({other,player}) : flocks.step({player,other});
        hits += static_cast<int>(contacts[tick%2].size());
        require(contacts[1-tick%2].empty(), "Changing slot order must not transfer a pass");
        int attacks = 0;
        for (const auto& flock : flocks.simulation().state().flocks) {
            if (flock.control.player != 42) continue;
            ++attacks;
            recovering |= flock.control.mode == BirdFlockMode::recovering;
        }
        require(attacks <= 1, "Only one flock can reserve a player, including through recovery");
        reserved |= attacks == 1;
        released = reserved && !attacks;
    }
    require(recovering && released && hits >= 4 && hits <= 5, "A reserved player must receive one bounded pass and be released");
}

void shelteredPlayer() {
    const auto scene = buildingScene();
    const viewer::CollisionWorld world(scene);
    viewer::BirdFlockSettings settings;
    settings.flockCount = 1;
    settings.birdsPerFlock = 12;
    viewer::BirdFlocks flocks(world, nullptr, scene.boundsMin, scene.boundsMax, {15, 12, 0}, settings);
    viewer::BirdFlockPlayer player;
    player.feet = {0, 2, 0};
    require(world.insideBuilding(player.feet, player.radius, player.height),
            "Shelter fixture must place the player inside a closed building");
    bool checkedSight = false;
    for (int tick = 0; tick < 900; ++tick) {
        require(flocks.update(1.f / 60, player).empty(),
                "Birds outside a closed building must not damage the sheltered player");
        checkedSight |= flocks.stats().sightChecks != 0;
        require(flocks.flocks().front().mode == viewer::BirdFlockMode::wandering,
                "A nearby player behind the building shell must not trigger attack acquisition");
    }
    require(checkedSight, "Shelter fixture must exercise sight rejection while the birds are nearby");
}
} // namespace

int main() {
    try {
        sweptContacts();
        proneBoxContacts();
        flightSpace();
        deterministicMotionAndBudget();
        waypointClearance();
        for (auto dodge : {Dodge::stand, Dodge::crouch, Dodge::drop, Dodge::sidestep, Dodge::cover})
            committedAttackAndDamage(dodge);
        committedAttackAndDamage(Dodge::stand, 1);
        targetReservation();
        shelteredPlayer();
        std::cout << "Bird flock tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Bird flock test failed: " << error.what() << '\n';
        return 1;
    }
}
