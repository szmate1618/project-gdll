#include "zombie_player_collision.hpp"
#include "zombie_layer.hpp"
#include "zombie_movement.hpp"
#include "zombie_lunge.hpp"
#include "fps_controller.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model floorModel() {
    viewer::Model model;
    auto& floor = model.primitives.emplace_back();
    for (glm::vec3 p : {glm::vec3(-10, 0, -10), {-10, 0, 10}, {10, 0, 10}, {10, 0, -10}}) {
        viewer::Vertex v; v.position = p; floor.vertices.push_back(v);
    }
    floor.indices = {0, 1, 2, 0, 2, 3}; model.draws.emplace_back();
    return model;
}
struct Fixture {
    viewer::ZombieLayer zombies;
    viewer::CollisionWorld world{floorModel()};
    viewer::ZombiePlayerCollision contacts{zombies};
    Fixture() {
        zombies.assets.emplace_back().model.boundsMax = {.3f, 1.8f, .3f};
        auto& zombie = zombies.instances.emplace_back();
        zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1), {0, .002f, -1});
        zombies.rebuildSpatialIndex(); zombies.setPerceptionEnabled(false);
        world.setCharacterContacts(contacts.source());
    }
};
void move(viewer::FPSController& player, const viewer::CollisionWorld& world, viewer::FPSInput input, int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
        player.update(1.f / 60, input, world);
        input.toggleProne = false;
    }
}
void playerBlocking() {
    Fixture f;
    auto& zombie = f.zombies.instances[0];
    zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1), {1, .002f, 0});
    f.zombies.rebuildSpatialIndex();
    viewer::FPSController player;
    require(player.spawn({0, 1.7f, 0}, f.world), "Player must spawn on the test floor");
    viewer::FPSInput input; input.yawDegrees = 0; input.forward = 1; input.run = true;
    move(player, f.world, input, 120);
    require(player.feet().x < .41f && player.feet().x > .35f && player.feet().y < .02f,
            "A running player must stop at a living zombie without tunneling or climbing it");
    input.forward = -1;
    move(player, f.world, input, 60);
    require(player.feet().x < -.5f, "A blocked player must be able to back away");
    player.teleport({0, .002f, 0});
    input.forward = 1; input.right = 1;
    move(player, f.world, input, 60);
    require(player.feet().z > .6f && player.feet().x > 1,
            "A glancing player must slide past a body instead of sticking to it");
    f.zombies.instances[0].ragdoll = true; f.zombies.rebuildSpatialIndex();
    player.teleport({0, .002f, 0}); input.right = 0;
    move(player, f.world, input, 60);
    require(player.feet().x > 1.5f, "A dead actor must leave the living-body collision index");
}
void zombieBlocking() {
    Fixture f;
    viewer::ZombiePlayer target;
    f.zombies.updateBehavior(.01f, target, f.world, 0);
    require(f.world.contacts({0, .002f, -.4f}, .3f, 1.8f, 0, 0, viewer::ContactPolicy::walking).empty(),
            "Generic scene walking queries must keep their existing character-free behavior");
    const auto blocked = viewer::moveZombieBody({0, .002f, -2}, {0, .002f, 2}, f.world);
    require(blocked.feet.z < -.599f && blocked.feet.z > -.62f && blocked.feet.y < .02f,
            "A zombie must stop at the player's body, including long subdivided movement");
    const auto slide = viewer::moveZombieBody({0, .002f, -2}, {2, .002f, 2}, f.world);
    require(slide.feet.x > .6f && slide.feet.z > 1,
            "Zombie movement must retain a route around the player");
    target.feet.y = 3;
    f.zombies.updateBehavior(.01f, target, f.world, 0);
    const auto otherFloor = viewer::moveZombieBody({0, .002f, -2}, {0, .002f, 2}, f.world);
    require(otherFloor.feet.z > 1.9f, "A player on another floor must not block zombie movement");
    require(f.world.contacts({0, .002f, -1}, .3f, 1.8f).empty(),
            "Scene-only collision queries must not acquire character bodies");
    require(f.world.lineOfSight({0, 1, 0}, {0, 1, -2}),
            "Character movement colliders must not block independent weapon/visibility queries");
}
void proneBodies() {
    Fixture f;
    viewer::FPSController player;
    require(player.spawn({0, 1.7f, 0}, f.world), "Prone fixture must spawn on its floor");
    viewer::FPSInput input; input.yawDegrees = -90; input.toggleProne = true;
    move(player, f.world, input, 65);
    require(player.collisionBox().has_value(), "Prone movement must use the player's box");
    input.toggleProne = false; input.forward = 1;
    move(player, f.world, input, 180);
    require(player.feet().z > -.53f && player.feet().z < -.4f,
            "A prone player's head/torso box must stop against a zombie");
    viewer::ZombiePlayer target;
    target.height = .45f; target.eyeHeight = .35f;
    target.collisionBox = viewer::CollisionBox{{0, .225f, .3f}, {.3f, .225f, .5f}, {1, 0, 0, 0}};
    f.zombies.updateBehavior(.01f, target, f.world, 0);
    const auto blocked = viewer::moveZombieBody({0, .002f, -2}, {0, .002f, 2}, f.world);
    require(blocked.feet.z < -.49f && blocked.feet.z > -.53f,
            "A zombie must respect the prone player's body box without stepping through it");
}
void replicaBodies() {
    viewer::ZombieLayer zombies;
    zombies.assets.emplace_back(); zombies.instances.resize(10000);
    for (auto& zombie : zombies.instances) zombie.removed = true;
    auto& shown = zombies.instances.back(); shown.removed = false;
    shown.restRoot = glm::translate(glm::mat4(1), {0, .002f, -1});
    viewer::ZombiePlayerCollision contacts(zombies, true);
    viewer::CollisionWorld world(floorModel()); world.setCharacterContacts(contacts.source());
    const auto query = [&] { return world.contacts({0, .002f, -.7f}, .3f, 1.8f, 0, 0, viewer::ContactPolicy::player); };
    require(query().empty(), "Unpublished replica slots must not become collision obstacles");
    contacts.publishReplicaBody(9999);
    require(!query().empty(), "Published living replica bodies must block client prediction");
    shown.restRoot = glm::translate(glm::mat4(1), {5, .002f, -1}); contacts.publishReplicaBody(9999);
    require(query().empty(), "Replicated movement must relocate the collision membership");
    shown.restRoot = glm::translate(glm::mat4(1), {0, .002f, -1}); shown.ragdoll = true;
    contacts.publishReplicaBody(9999);
    require(query().empty(), "A replicated death must remove its living collider immediately");
    require(!zombies.navigation() && zombies.behaviors.entries().empty() && zombies.crowdStats().moves == 0,
            "Prediction colliders must not initialize replica navigation or simulation behavior");
}
void lungeContact() {
    Fixture f;
    viewer::ZombiePlayer target;
    f.zombies.updateBehavior(.01f, target, f.world, 0);
    auto& zombie = f.zombies.instances[0];
    viewer::ZombieCrowd crowd; crowd.reset(1); crowd.update(0, glm::vec3(zombie.restRoot[3]));
    viewer::ZombieLunge lunge;
    require(viewer::beginZombieLunge(lunge, zombie, target, 0), "The root lunge must start");
    std::vector<viewer::ZombieAttackHit> hits;
    std::size_t rays = 0;
    for (int tick = 0; tick < 90; ++tick) {
        viewer::stepZombieLunge(lunge, zombie, f.world, crowd, 0, &target, 1, 1.f / 60, tick / 60., hits, rays);
        crowd.update(0, glm::vec3(zombie.restRoot[3]));
        require(glm::length(glm::vec2(zombie.restRoot[3].x, zombie.restRoot[3].z)) >= .599f,
                "A root lunge must retain its own continuous player boundary");
    }
    require(hits.size() == 1 && hits[0].damage > 0,
            "Body blocking must preserve the lunge's single damage contact, rather than stopping it short of its hit sweep");
}
}
int main() {
    try { playerBlocking(); zombieBlocking(); proneBodies(); replicaBodies(); lungeContact(); std::cout << "Zombie/player blocking and replica collision checks passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
