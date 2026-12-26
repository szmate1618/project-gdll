#include "box_layer.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"

#include <box3d/box3d.h>
#include <algorithm>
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

void capsuleContactOrder() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer props(physics), items(physics);
    viewer::CollisionWorld world(viewer::Model{});
    world.setBoxes(&props);
    world.setItemBoxes(&items);
    props.addCompound({0, .9f, 0}, {
        {viewer::PropColliderShape::Box, {.45f, 0, 0}, {.2f, .8f, .25f}},
        {viewer::PropColliderShape::Sphere, {-.4f, 0, 0}, glm::vec3(.2f)}});
    items.add({0, .9f, .42f}, {.6f, 1.6f, .4f});

    // Both clipped points on the first face precede the sphere, then the item.
    // Stop at each possible prefix, including midway through the first face.
    struct Probe {
        std::size_t limit;
        std::vector<viewer::Contact> hits;
        bool reachedCharacters = false;
    };
    Probe probe{};
    world.setCharacterContacts({&probe, [](void* context, glm::vec3, float, float, float,
                                           viewer::ContactPolicy, viewer::ContactVisitor) {
        static_cast<Probe*>(context)->reachedCharacters = true;
    }});
    const std::vector<glm::vec3> normals{{-1,0,0}, {-1,0,0}, {1,0,0}, {0,0,-1}, {0,0,-1}};
    for (std::size_t limit = 1; limit <= normals.size() + 1; ++limit) {
        probe = {limit, {}};
        world.visitContacts({}, .3f, 1.8f, 0, 0, {&probe, [](void* context, const viewer::Contact& contact) {
            auto& probe = *static_cast<Probe*>(context);
            probe.hits.push_back(contact);
            return probe.hits.size() < probe.limit;
        }}, nullptr, viewer::ContactPolicy::player);
        const auto& hits = probe.hits;
        require(hits.size() == std::min(limit, normals.size()) && probe.reachedCharacters == (limit > normals.size()),
                "A declined contact must stop the current part and every later source");
        for (std::size_t i = 0; i < hits.size(); ++i)
            require(glm::dot(hits[i].normal, normals[i]) > .99f, "Live contacts changed part or layer order");
        if (hits.size() >= 2) require(hits[0].point.y < hits[1].point.y, "Box face contact order changed");
    }
}

void liveMovementQueries() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    auto other = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer props(physics), items(physics), foreignItems(other);
    viewer::VehicleLayer cars(physics), foreignCars(other);
    viewer::CollisionWorld world(viewer::Model{});
    world.setVehicles(&cars);
    world.setBoxes(&props);
    world.setItemBoxes(&items);

    viewer::WalkingGroundCache support;
    viewer::ContactCandidates candidates;
    const auto ground = [&] { return world.walkingGroundAt(0, 0, -2, 4, &support); };
    const auto clear = [&] { return world.simpleTravelerClear({-2,0,0}, {2,0,0}, .3f, 1.8f, candidates); };
    const auto blocked = [&](float x) {
        return !world.contacts({x,0,0}, .3f, 1.8f, .002f, .05f, viewer::ContactPolicy::zombieEnvironment).empty();
    };
    bool reachedPlayer = false;
    world.setCharacterContacts({&reachedPlayer, [](void* context, glm::vec3, float, float, float,
                                                   viewer::ContactPolicy, viewer::ContactVisitor) {
        *static_cast<bool*>(context) = true;
    }});
    world.contacts({}, .3f, 1.8f, .002f, .05f, viewer::ContactPolicy::zombie);
    require(reachedPlayer && !ground() && clear(), "Empty prop space must still test player contacts");

    // A cold empty query cannot prove anything about a later pose or new category.
    viewer::BoxSpawnMotion motion;
    motion.filter.categoryBits = 1ull << 47;
    const auto item = items.add({0,.5f,0}, {1,1,1}, motion);
    require(ground() && blocked(.7f) && !clear(), "New item category missing from movement queries");
    const auto body = b3Shape_GetBody(items.colliderShape(item, 0));
    physics->beginCraftingHold(body);
    require(!ground() && !blocked(.7f) && !clear(), "Held items only invalidate the coarse travel shortcut");
    physics->endCraftingHold(body);
    require(ground() && blocked(.7f), "Released item must immediately support and block walking");
    items.remove(item);
    require(!ground() && !blocked(.7f) && clear(), "Removed item left stale movement contacts");

    const auto car = cars.add({0,.68f,0});
    const auto roof = ground();
    require(roof && std::abs(roof->height - 1.56f) < .002f && blocked(.83f) && !clear(),
            "Parked cars must supply roof support, capsule contacts and travel blockers");
    require(world.contacts({.83f,0,0}, .3f, 1.8f, 0, 0, viewer::ContactPolicy::seatedLean).empty(),
            "Seated lean must still ignore the car");
    auto pose = cars.pose(car);
    pose.chassis.center.z += 12;
    for (auto& wheel : pose.wheels) wheel[3].z += 12;
    cars.setPose(car, pose, {});
    require(!ground() && !blocked(.83f) && clear(), "Replicated vehicle move left a stale blocker");

    // Leave the original world empty at the probe. A query there alone would
    // incorrectly reject a hit in a replacement layer owned by another world.
    foreignItems.add({0,.5f,0}, {1,1,1});
    world.setItemBoxes(&foreignItems);
    require(ground() && blocked(.7f) && !clear(), "Missed a separate item world");
    world.setItemBoxes(&items);
    world.setBoxes(&foreignItems);
    require(ground() && blocked(.7f) && !clear(), "Missed a separate prop world");
    world.setBoxes(&props);
    foreignCars.add({0,.68f,0});
    world.setVehicles(&foreignCars);
    require(ground() && blocked(.83f) && !clear(), "Missed a separate vehicle world");
    world.setVehicles(nullptr);
    require(!ground() && !blocked(.83f) && clear(), "Detached car still affected movement");
}

void rotatedCapsuleQueries() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer props(physics);
    const std::vector<viewer::PropCollider> parts{
        {viewer::PropColliderShape::Box, {-.8f, 0, 0}, {.07f, .8f, .12f}},
        {viewer::PropColliderShape::Box, {.4f, .2f, 0}, {.6f, .08f, .22f}, 0,
         glm::angleAxis(.6f, glm::vec3(0, 0, 1))}};
    const auto id = props.addCompound({0, .9f, 0}, parts);
    props.setPose(id, {2048, .9f, -3000}, glm::angleAxis(.8f, glm::normalize(glm::vec3(1, 2, 3))));
    const auto body = props.pose(id);
    // Compare the filtered path against exhaustive Box3D contacts for each
    // part. Include a point axis, walking padding and wide passing clearance.
    for (float height : {.6f, 1.8f}) for (float skin : {0.f, .002f, 3.f}) {
        std::size_t overlaps = 0;
        for (int i = -90; i <= 90; ++i) {
            const auto feet = body.center + glm::vec3(.05f * i, -.5f * height, .1f);
            std::vector<viewer::Contact> expected, actual;
            for (const auto& part : parts) {
                const viewer::BoxPose pose{id, body.center + body.rotation * part.center, part.halfExtents,
                                           body.rotation * part.rotation};
                const auto hits = viewer::boxContacts(pose, feet, .3f, height, skin);
                expected.insert(expected.end(), hits.begin(), hits.end());
            }
            props.appendContacts(feet, .3f, height, skin, actual);
            require(actual.size() == expected.size(), "Capsule filtering changed the rotated compound contact count");
            for (std::size_t j = 0; j < actual.size(); ++j)
                require(actual[j].normal == expected[j].normal && actual[j].point == expected[j].point &&
                        actual[j].depth == expected[j].depth, "Capsule filtering changed a rotated contact");
            if (!expected.empty()) ++overlaps;
        }
        require(overlaps > 0 && overlaps < 181, "The reference sweep must include both overlaps and misses");
    }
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
        capsuleContactOrder();
        liveMovementQueries();
        rotatedCapsuleQueries();
        pushes();
        std::cout << "Ground item collision tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
