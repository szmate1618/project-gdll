#include "box_layer.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "physics_world.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void compoundItems() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer crates(physics), items(physics);
    viewer::CollisionWorld world(viewer::Model{});
    world.setBoxes(&crates);
    world.setItemBoxes(&items);
    require(world.empty(), "Empty prop owners must leave the scene empty");

    viewer::WalkingGroundCache supportCache;
    viewer::ContactCandidates contactCache;
    require(!world.walkingGroundAt(0, 0, -1, 2, &supportCache), "Empty ground cache must have no support");
    require(world.simpleTravelerClear({0, 0, 2}, {0, 0, -2}, .2f, 1.8f, contactCache),
            "Empty traveler region must be clear before a live item arrives");

    // Tabletop and four legs: the broad body bounds include open space below
    // the top, which must remain empty in movement and visibility queries.
    std::vector<viewer::PropCollider> parts{{viewer::PropColliderShape::Box, {0, .4f, 0}, {.8f, .05f, .6f}}};
    for (const float x : {-.65f, .65f}) for (const float z : {-.45f, .45f})
        parts.push_back({viewer::PropColliderShape::Box, {x, -.05f, z}, {.05f, .4f, .05f}});
    const auto table = items.addCompound({0, .45f, 0}, parts);
    require(!world.empty(), "Ground inventory bodies must make an otherwise empty scene nonempty");
    require(world.contacts(glm::vec3(0), .12f, .55f).empty(), "Capsules must fit between the table legs");
    require(!world.contacts(glm::vec3(0, .75f, 0), .12f, .4f).empty(), "Capsules must collide with the tabletop");
    require(world.contacts(viewer::CollisionBox{{0, .3f, 0}, {.2f, .2f, .2f}}).empty(),
            "Oriented boxes must preserve the void under the tabletop");
    require(!world.contacts(viewer::CollisionBox{{0, .85f, 0}, {.2f, .08f, .2f}}).empty(),
            "Oriented boxes must collide with authored item parts");
    const auto support = world.walkingGroundAt(0, 0, -1, 2, &supportCache);
    require(support && std::abs(support->height - .9f) < .001f,
            "Cached walking queries must see newly added item support");
    require(!world.groundAt(0, 0, -1, 2, true) && !world.staticGroundAt(0, 0, -1, 2),
            "Terrain and static-support queries must exclude movable items");
    require(world.lineOfSight({0, .4f, 2}, {0, .4f, -2}), "Sight must pass through the table leg gap");
    require(!world.lineOfSight({0, .85f, 2}, {0, .85f, -2}), "The tabletop must obstruct sight");
    require(!world.debugLines({0, .5f, 0}, 2).empty(), "Ground item colliders must appear in collision debug lines");
    require(!world.simpleTravelerClear({0, 0, 2}, {0, 0, -2}, .2f, 1.8f, contactCache),
            "Cached coarse travel must fall back around a newly added item");

    // Read-only queries and caller caches must follow a live moved body.
    items.setPose(table, {4, .45f, 0}, glm::angleAxis(glm::radians(37.f), glm::vec3(0, 1, 0)));
    const auto revision = items.revision();
    require(!world.walkingGroundAt(0, 0, -1, 2, &supportCache), "Item motion must invalidate former support without rebuilding static caches");
    require(world.simpleTravelerClear({0, 0, 2}, {0, 0, -2}, .2f, 1.8f, contactCache),
            "Moved items must release a cached travel region");
    require(!world.contacts(glm::vec3(4, .75f, 0), .12f, .4f).empty(), "Contacts must follow rotated live item parts");
    require(items.revision() == revision, "Collision queries must not mutate ground inventory bodies");

    // Both owners remain visible, and detaching items leaves crate queries intact.
    crates.add({0, .5f, 0}, {1, 1, 1});
    require(world.groundAt(0, 0, -1, 2).has_value() && world.groundAt(4, 0, -1, 2).has_value(),
            "Ordinary boxes and item boxes must participate together");
    world.setItemBoxes(nullptr);
    require(!world.groundAt(4, 0, -1, 2) && world.groundAt(0, 0, -1, 2).has_value(),
            "Detaching item boxes must preserve the ordinary box source");

    const auto single = world.contacts(glm::vec3(.45f, 0, 0), .2f, 1.8f).size();
    world.setItemBoxes(&crates);
    require(world.contacts(glm::vec3(.45f, 0, 0), .2f, 1.8f).size() == single,
            "Aliasing the borrowed box sources must not duplicate contacts");
}

void pushes() {
    for (const bool oriented : {false, true}) {
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::BoxLayer items(physics);
        viewer::CollisionWorld world(viewer::Model{});
        world.setItemBoxes(&items);
        const auto item = items.add({0, .5f, 0}, {1, 1, 1});
        const auto before = items.velocity(item);
        if (oriented)
            world.pushBoxes(viewer::CollisionBox{{0, .5f, .55f}, {.2f, .4f, .2f}}, {0, 0, -2}, 1.f / 60);
        else world.pushBoxes({0, 0, .6f}, .2f, 1.8f, {0, 0, -2}, 1.f / 60);
        require(items.velocity(item).z < before.z, "Walking pushes must reach the ground inventory body owner");
    }
}
}

int main() {
    try {
        compoundItems();
        pushes();
        std::cout << "Ground item collision tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
