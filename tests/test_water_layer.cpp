#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "tree_layer.hpp"
#include "water_layer.hpp"
#include "zombie_movement.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

glm::vec3 walk(glm::vec3 start, glm::vec2 destination, const viewer::CollisionWorld& world) {
    auto moved = viewer::moveZombieBody(start, {destination.x, start.y, destination.y}, world);
    require(glm::length(glm::vec2(moved.feet.x, moved.feet.z) - destination) < .02f,
            "Zombie stopped before reaching the destination");
    return moved.feet;
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Expected the water fixture directory");
    const auto town = std::filesystem::path(argv[1]) / "town.glb";
    auto model = viewer::loadModel(town);
    const auto water = town.parent_path() / "water.glb";
    bool staleRejected = false;
    try { viewer::applyWaterLayer(model, water, water); }
    catch (const std::runtime_error&) { staleRejected = true; }
    require(staleRejected, "Accepted a companion for a different map");
    viewer::TreeLayer trees;
    auto& tree = trees.instances.emplace_back();
    tree.transform[3] = {0, 0, 10, 1};
    tree.boundsMax.y = 5;
    viewer::applyWaterLayer(model, water, town, &trees);
    require(tree.transform[3].y < -2.9f && std::abs(tree.boundsMax.y - tree.transform[3].y - 5) < .001f,
            "Tree roots or their visibility bounds floated above the creek");
    viewer::CollisionWorld world(model);
    struct Deck { float z, thickness, halfWidth; };
    for (const auto& [z, thickness, halfWidth] : {Deck{0, .60f, 3.30f}, Deck{-22, .30f, 1.15f}}) {
        const auto bed = world.walkingGroundAt(0, z, -10, -1);
        require(bed && bed->terrain && bed->height < -2.9f, "Original terrain or water blocks the creek bed");
        const auto top = world.groundAt(0, z, -1, 1, true);
        require(top && top->terrain && std::abs(top->height) < .02f, "Missing road ground for vehicles and spawns");
        const auto bottom = world.staticSurface({0, bed->height + .02f, z}, {0, 1, z});
        require(bottom && std::abs(top->height - bottom->point.y - thickness) < .005f, "Wrong slab thickness");
        require(bottom->point.y - bed->height >= 1.9f, "Standing capsule cannot pass under the slab");
        require(world.walkingGroundAt(0, z + halfWidth - .02f, -1, 1).has_value(), "Missing concrete overhang");
        require(!world.walkingGroundAt(0, z + halfWidth + .02f, -1, 1), "Slab extends beyond the specified overhang");
    }
    const auto bed = walk({-15, 0, 10}, {0, 10}, world);
    require(bed.y < -2.9f, "Zombie stood on the water surface");
    const auto farBank = walk(bed, {15, 10}, world);
    require(std::abs(farBank.y) < .02f, "Zombie failed to climb back onto dry land");
    const auto channel = walk(farBank, {0, 10}, world);
    const auto underBoth = walk(channel, {0, -32}, world);
    require(underBoth.y < -2.9f, "Zombie climbed onto an overhead crossing");
    require(std::abs(walk(underBoth, {-15, -32}, world).y) < .02f, "Zombie failed to exit on the other bank");
    require(std::abs(walk({-15, 0, 0}, {15, 0}, world).y) < .02f, "Road crossing is impassable");

    viewer::FPSController player;
    require(player.spawn({23, 1, 6}, world), "Player could not enter the shallow ditch");
    viewer::FPSInput input;
    input.toggleProne = true;
    player.update(player.config().fixedDt, input, world);
    input.toggleProne = false;
    input.forward = 1;
    for (int i = 0; i < 2400 && player.feet().z > -6; ++i)
        player.update(player.config().fixedDt, input, world);
    require(player.stance() == viewer::PlayerStance::Prone && player.feet().z <= -6 && player.feet().y < -1,
            "Prone player could not crawl through the shallow road crossing");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
