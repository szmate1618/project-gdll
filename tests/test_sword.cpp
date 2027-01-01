#include "sword_combat.hpp"
#include "sword_geometry.hpp"
#include "inventory/item_config.hpp"
#include "zombie_layer.hpp"
#include "collision_world.hpp"
#include "sword_fixture.hpp"
#include "dog_hit_query.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void gestures() {
    for (const glm::vec2 drag : {glm::vec2(-40, 0), {40, 0}, {0, 40}, {0, -40},
            {-30, 30}, {30, 30}, {-30, -30}, {30, -30}}) {
        viewer::SwordMelee sword;
        sword.drag(drag); require(!sword.update(1), "Mouse look must not initiate a cut");
        sword.trigger(true); sword.drag(drag * .1f);
        require(!sword.update(1), "Small mouse jitter must not initiate a cut");
        sword.drag(drag);
        require(sword.update(1), "Held directional drag must initiate a cut");
        require(!sword.update(1.1), "Holding still must not repeat a cut");
        const auto direction = glm::normalize(drag);
        auto pose = sword.pose(1);
        const auto start = glm::vec3(viewer::swordTransform(pose) * glm::vec4(0, viewer::swordBladeTip, 0, 1));
        pose.elapsed = viewer::swordWindupSeconds + viewer::swordCutSeconds;
        const auto end = glm::vec3(viewer::swordTransform(pose) * glm::vec4(0, viewer::swordBladeTip, 0, 1));
        const glm::vec2 pivot(0, -.06f);
        require(glm::dot(glm::vec2(start) - pivot, direction) < -.8f,
                "Sword must snap to the side opposite the drag");
        const auto startGrip = glm::vec3(viewer::swordTransform(sword.pose(1))[3]);
        const auto endGrip = glm::vec3(viewer::swordTransform(pose)[3]);
        require(std::abs(start.z - startGrip.z) < 1e-6f && std::abs(end.z - endGrip.z) < 1e-6f,
                "Both cut endpoints must point 90 degrees away from forward at the grip");
        require(glm::dot(glm::vec2(end) - pivot, direction) > .8f,
                "Sword must finish its cut in the drag direction");
        sword.trigger(false);
        require(sword.pose(1.2).elapsed > 0, "Release must allow the current cut to finish");
        sword.trigger(true); sword.drag(drag);
        require(!sword.update(1.3) && !sword.update(2), "Gestures during recovery must not queue a later cut");
        sword.trigger(false); sword.trigger(true); sword.drag(drag);
        require(sword.update(2), "A fresh press after recovery must allow another cut");
        sword.cancel(); sword.drag(drag);
        require(!sword.update(3) && sword.pose(3).elapsed < 0, "Cancellation must clear active and pending cuts");
        sword.trigger(true); sword.drag(drag);
        require(!sword.update(4), "Cancellation must require a physical release before rearming");
    }
}
void heldSwings() {
    for (const glm::vec2 drag : {glm::vec2(-40, 0), {40, 0}, {0, 40}, {0, -40},
            {-30, 30}, {30, 30}, {-30, -30}, {30, -30}}) {
        viewer::SwordMelee sword;
        sword.trigger(true); sword.drag(drag);
        require(sword.update(1), "The initial held drag must start a cut");
        const double ready = 1.0 + viewer::swordDurationSeconds;
        sword.drag(-drag);
        require(!sword.update(1.2), "Moving during a cut must not interrupt it");
        sword.drag(glm::normalize(drag) * 5.f);
        require(!sword.update(ready - .001) && !sword.update(ready + .001),
                "Recovery motion, including small movements, must not queue the next cut");
        require(!sword.update(2), "Holding still after recovery must not repeat a cut");
        // Repeated held input is how the multiplayer server samples a hold.
        sword.trigger(true);
        const auto nextDirection = -glm::normalize(drag);
        sword.drag(nextDirection * 6.f);
        require(!sword.update(2), "Each cut must require its own drag threshold");
        sword.drag(nextDirection * 8.f);
        require(sword.update(2) && glm::distance(sword.pose(2).direction, nextDirection) < 1e-6f,
                "A fresh reverse drag must start another cut without releasing the button");
        require(!sword.update(3), "A held gesture must be consumed exactly once");
        sword.drag(drag);
        require(sword.update(3), "Another fresh drag must allow a third cut in the same hold");
        sword.cancel(); sword.trigger(true); sword.drag(drag);
        require(!sword.update(4), "Cancellation must still suppress a held button until release");
        sword.trigger(false); sword.trigger(true); sword.drag(drag);
        require(sword.update(4), "A physical release must rearm a cancelled hold");
    }
}
void scaledTiming() {
    viewer::SwordMelee sword;
    sword.setPlaybackRate(.5f);
    sword.trigger(true); sword.drag({-40, 0});
    require(sword.update(1) && sword.playbackRate() == .5f,
            "A new cut must latch its configured swing speed");
    require(std::abs(sword.pose(1.4).elapsed - .2f) < 1e-6f,
            "A slower swing must advance the rendered pose at its physical speed");
    sword.stopAt(.18f);
    sword.setPlaybackRate(2.f);
    const auto sampled = sword.pose(1.4);
    const auto advanced = viewer::advanceMeleePose(sampled, .2, sword.playbackRate());
    require(std::abs(advanced.elapsed - sword.pose(1.6).elapsed) < 1e-6f && advanced.stoppedElapsed == .18f,
            "Network playback must preserve the active speed and contact clamp");
    sword.drag({40, 0});
    const double slowedReady = sword.startedAt() + viewer::swordDurationSeconds / sword.playbackRate();
    require(!sword.update(1.6) && sword.pose(slowedReady - .01).elapsed >= 0 && sword.pose(slowedReady + .01).elapsed < 0,
            "The speed of an active cut must also govern its full recovery");
    require(!sword.update(slowedReady + .01), "Movement during a slowed recovery must not queue the next cut");
    sword.drag({40, 0});
    require(sword.update(slowedReady + .01) && sword.playbackRate() == 2.f &&
            std::abs(sword.pose(slowedReady + .11).elapsed - .2f) < 1e-6f,
            "A changed playback rate must begin with the next fresh cut");
    const double ready = sword.startedAt() + viewer::swordDurationSeconds / sword.playbackRate();
    sword.drag({-40, 0});
    require(!sword.update(ready - 1e-6), "A fast swing must retain its recovery until the boundary");
    sword.drag({-40, 0});
    require(sword.update(ready + 1e-6), "A fast swing must accept a fresh cut after its recovery boundary");
}
void thrustGestures() {
    viewer::SwordMelee sword;
    sword.setThrustPlaybackRate(.5f);
    sword.thrust(true);
    require(sword.update(1) && sword.pose(1).attack == viewer::MeleeAttack::Thrust,
            "A secondary press must start a forward thrust without a mouse drag");
    sword.setThrustPlaybackRate(2.f);
    require(sword.playbackRate() == .5f && std::abs(sword.pose(1.4).elapsed - .2f) < 1e-6f,
            "Strength changes must preserve the active thrust's latched speed");
    sword.thrust(false); sword.thrust(true);
    require(!sword.update(1.4) && !sword.update(3),
            "A thrust pressed during recovery must be consumed instead of queued");
    sword.thrust(true);
    require(!sword.update(3), "Holding secondary through recovery must not repeat a thrust");
    sword.thrust(false); sword.thrust(true);
    require(sword.update(3) && sword.playbackRate() == 2.f,
            "A new secondary press must use the updated physical thrust speed");
    sword.stopAt(.18f);
    const auto advanced = viewer::advanceMeleePose(sword.pose(3.1), .02, sword.playbackRate());
    require(advanced.attack == viewer::MeleeAttack::Thrust && advanced.playbackRate == 2.f &&
            advanced.stoppedElapsed == .18f,
            "Advancing a network pose must retain the thrust kind, speed and contact stop");
    sword.cancel(); sword.thrust(true);
    require(!sword.update(4), "Cancellation must suppress a held secondary button until release");
    sword.thrust(false); sword.thrust(true);
    require(sword.update(4), "Releasing secondary must rearm a cancelled thrust");
    sword.thrust(false);
    require(sword.pose(4.1).elapsed >= 0, "A secondary release must let an active thrust finish");
    sword.setPlaybackRate(.75f); sword.trigger(true); sword.drag({-40, 0});
    require(sword.update(5) && sword.pose(5).attack == viewer::MeleeAttack::Swing && sword.playbackRate() == .75f,
            "Left-drag cuts must keep their separate swing speed after a thrust");
}
void geometryAndItem() {
    const auto item = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "sword");
    require(item.gameplay().melee && item.gameplay().ammoPerShot == 0 && item.hasTag("bladed"),
            "Sword must load as a bladed melee item without ammunition");
    const auto model = viewer::makeSwordModel();
    const auto& parts = item.inventory().model.parts;
    require(model.primitives.size() == 2 && model.draws.size() == 2 && parts.size() == 2 &&
            model.draws[0].name == "blade" && model.draws[1].name == "handle",
            "The Laser Sword must have only a blade and a handle");
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& mesh = model.primitives.at(model.draws[i].primitive);
        const auto& part = parts[i];
        require(part.name == model.draws[i].name && mesh.indices.size() == 60 &&
                model.materials.at(mesh.material).unlit == (i == 0),
                "Both parts must be hexagonal prisms with only the blade emitting light");
        const float radius = i == 0 ? .016f : .023f;
        const float bottom = i == 0 ? viewer::swordBladeBase : -.23f;
        const float top = i == 0 ? viewer::swordBladeTip : viewer::swordBladeBase;
        for (const auto& v : mesh.vertices) {
            const auto p = v.position;
            require(std::abs(glm::length(glm::vec2(p.x, p.z)) - radius) < 1e-6f &&
                    (std::abs(p.y - bottom) < 1e-6f || std::abs(p.y - top) < 1e-6f),
                    "The hexagonal cross section must extend the full length of each part");
        }
        double volume = 0;
        for (std::size_t j = 0; j < mesh.indices.size(); j += 3) {
            const auto a = mesh.vertices.at(mesh.indices[j]).position;
            const auto b = mesh.vertices.at(mesh.indices[j + 1]).position;
            const auto c = mesh.vertices.at(mesh.indices[j + 2]).position;
            require(glm::length(glm::cross(b - a, c - a)) > 1e-8f, "Sword must not contain degenerate faces");
            volume += glm::dot(glm::dvec3(a), glm::cross(glm::dvec3(b), glm::dvec3(c))) / 6;
        }
        const double expected = 1.5 * std::sqrt(3.) * radius * radius * (top - bottom);
        require(std::abs(volume - expected) < 1e-8, "Each prism must be closed with outward winding");
    }
}
void contacts() {
    const auto run = [](bool wall, bool far, bool cancel) {
        viewer::Model scene;
        if (wall) {
            viewer::Primitive p;
            for (const glm::vec3 point : {glm::vec3(-4, -1, -.6f), {4, -1, -.6f},
                    {4, 4, -.6f}, {-4, 4, -.6f}}) {
                viewer::Vertex v; v.position = point; p.vertices.push_back(v);
            }
            p.indices = {0, 1, 2, 0, 2, 3}; scene.primitives.push_back(p); scene.draws.emplace_back();
        }
        viewer::CollisionWorld world(scene);
        viewer::ZombieLayer zombies;
        viewer::AnimatedModel asset; asset.model.boundsMin = {-.3f, 0, -.3f}; asset.model.boundsMax = {.3f, 1.8f, .3f};
        zombies.assets.push_back(std::move(asset));
        viewer::ZombieInstance zombie;
        zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1), {0, 0, far ? -5.f : -1.2f});
        zombies.instances.push_back(zombie); zombies.rebuildSpatialIndex();
        viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
        viewer::SwordMelee sword; viewer::SwordCombat combat;
        sword.trigger(true); sword.drag({-40, 0}); require(sword.update(1), "Test cut failed to start");
        const auto hp = [&] { const auto* injury = zombies.damage().injury(0); return injury ? injury->health : 1.f; };
        combat.update(sword, camera, 1.05, 1.05, world, &zombies, nullptr);
        require(hp() == 1.f, "Windup must not damage actors");
        if (cancel) sword.cancel();
        // One late update must consume the full finite cut, including a frame stall.
        combat.update(sword, camera, 2, 2, world, &zombies, nullptr);
        const auto health = hp();
        require((health < 1.f) == (!wall && !far && !cancel), "Sword reach, wall occlusion or cancellation failed");
        combat.update(sword, camera, 3, 3, world, &zombies, nullptr);
        require(hp() == health, "A cut must not damage the same actor twice");
        require(combat.hitEvents() == ((!wall && !far && !cancel) ? 1u : 0u),
                "Sword feedback must require contact and must not replay a swing, wall hit or miss");
    };
    run(false, false, false); run(true, false, false); run(false, true, false); run(false, false, true);
}

viewer::DogLayer dogTargets() {
    viewer::DogLayer dogs;
    auto& asset = dogs.assets.emplace_back();
    auto& primitive = asset.model.primitives.emplace_back();
    for (const glm::vec3 point : {glm::vec3(-.5f, 0, 0), {.5f, 0, 0}, {.5f, 2, 0}, {-.5f, 2, 0}}) {
        viewer::Vertex vertex; vertex.position = point; primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    asset.animation.resize(1);
    dogs.assetBounds.push_back({{-.5f, 0, -.01f}, {.5f, 2, .01f}});
    dogs.instances.resize(2);
    dogs.instances[0].root = dogs.instances[0].transform = glm::translate(glm::mat4(1), {0, 0, -1});
    dogs.instances[1].root = dogs.instances[1].transform = glm::translate(glm::mat4(1), {100, 0, 100});
    dogs.rebuildSpatialIndex();
    return dogs;
}

void itemDamagePolicy() {
    const auto native = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "sword");
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
    for (const auto configured : {std::optional<float>(.137f), std::optional<float>(0), std::optional<float>{}}) {
        auto inventory = native.inventory(); inventory.meleeDamage = configured;
        const viewer::Item item(native.prototype(), inventory, native.gameplay(), native.tags());
        auto zombies = sword_fixture::population();
        viewer::SwordMelee sword; viewer::SwordCombat combat;
        sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
        combat.update(sword, camera, 1.27, 1.27, world, &zombies, nullptr, &item);
        const auto* injury = zombies.damage().injury(0);
        if (configured && *configured == 0) {
            combat.update(sword, camera, 1.4, 1.4, world, &zombies, nullptr, &item);
            require(!injury && !zombies.instances[0].ragdoll && zombies.instances[0].severedJoint == -1,
                    "An explicit zero sword damage must suppress both ordinary injury and cutting kills");
        } else if (configured) {
            require(injury && std::abs(injury->health - .863f) < 1e-6f,
                    "A native sword must honor its configured continuous damage exactly");
        } else {
            require(injury && injury->health < 1 && std::abs(injury->health - .8f) > 1e-4f,
                    "A native sword without configured damage must use contact-based impact damage");
            auto moving = sword_fixture::population();
            const glm::vec3 velocity(.8f, 0, -.3f);
            moving.instances[0].locomotionVelocity = velocity;
            viewer::SwordMelee movingSword; viewer::SwordCombat movingCombat;
            movingSword.trigger(true); movingSword.drag({-40, 0}); movingSword.update(1);
            movingCombat.update(movingSword, camera, 1.27, 1.27, world, &moving, nullptr, &item, velocity);
            require(moving.damage().injury(0) && std::abs(moving.damage().injury(0)->health - injury->health) < 1e-6f,
                    "Common player and target translation must cancel from native sword impact damage");
        }
    }
    auto inventory = native.inventory(); inventory.meleeDamage = .137f;
    const viewer::Item item(native.prototype(), inventory, native.gameplay(), native.tags());
    auto dogs = dogTargets(); viewer::SwordMelee sword; viewer::SwordCombat combat;
    sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
    combat.update(sword, camera, 1.4, 1.4, world, nullptr, &dogs, &item);
    require(std::abs(dogs.instances[0].health - .863f) < 1e-6f,
            "Native sword damage overrides must also apply to dog contacts");
}

void dogQueries() {
    auto dogs = dogTargets();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::DogMeleeQuery query(&dogs, {0, 1.5f, 0}, 2.5f, 0);
    const glm::vec3 start(0, 1, 0);
    require(!query.trace(start, {0, 1, -.5f}, world), "A dog beyond a finite blade must not be hit");
    const auto hit = query.trace(start, {0, 1, -1}, world);
    require(hit && hit->dog == 0 && std::abs(hit->distance - 1) < 1e-6f,
            "The finite blade endpoint must hit a nearby dog");
    const auto shot = dogs.traceShot(start, {0, 0, -1}, world, 0);
    require(shot && shot->dog == hit->dog && std::abs(shot->distance - hit->distance) < 1e-6f,
            "Sword and firearm dog contact geometry must agree");
    dogs.damage(0, 1);
    require(!query.trace(start, {0, 1, -2}, world), "A cached dog surface must stop receiving hits after death");

    // Query across a grid boundary, retaining geometry rooted beyond the range.
    dogs = dogTargets();
    dogs.instances[0].root = dogs.instances[0].transform = glm::translate(glm::mat4(1), {20.1f, 0, -4});
    for (auto& vertex : dogs.assets[0].model.primitives[0].vertices) vertex.position.z += 3;
    dogs.assetBounds[0] = {{-.5f, 0, 2.99f}, {.5f, 2, 3.01f}};
    dogs.rebuildSpatialIndex();
    std::vector<std::size_t> ids;
    dogs.queryMeleeNear({19.9f, 1, 0}, 2.5f, ids);
    require(ids == std::vector<std::size_t>{0}, "Dog selection must include overlapping geometry across cell/range boundaries");
    viewer::DogMeleeQuery boundary(&dogs, {19.9f, 1, 0}, 2.5f, 0);
    require(boundary.trace({20.1f, 1, 0}, {20.1f, 1, -2}, world).has_value(),
            "An in-range head/tail must be hittable when its feet lie outside the radius");
    dogs.instances[0].removed = true;
    require(!boundary.trace({20.1f, 1, 0}, {20.1f, 1, -2}, world), "Removed dogs must be excluded from cached queries");
}

void swordDogs() {
    for (const bool blocked : {false, true}) {
        auto dogs = dogTargets();
        viewer::Model scene;
        if (blocked) {
            scene = dogs.assets[0].model;
            for (auto& vertex : scene.primitives[0].vertices) {
                vertex.position.x *= 8; vertex.position.y *= 2; vertex.position.z = -.5f;
            }
            scene.draws.emplace_back();
        }
        const viewer::CollisionWorld world(scene);
        viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
        viewer::SwordMelee sword; viewer::SwordCombat combat;
        sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
        combat.update(sword, camera, 1.25, 1.25, world, nullptr, &dogs);
        combat.update(sword, camera, 1.4, 1.4, world, nullptr, &dogs);
        combat.update(sword, camera, 2, 2, world, nullptr, &dogs);
        require(std::abs(dogs.instances[0].health - (blocked ? 1.f : .8f)) < 1e-6f,
                "A sword must damage each nearby dog once per swing and respect wall occlusion");
        require(dogs.instances[1].health == 1, "A sword must not damage a distant dog");
    }
}

void bodyThenJoint() {
    const viewer::CollisionWorld world(viewer::Model{});
    for (const bool back : {false, true}) for (const bool fatal : {false, true}) {
        auto zombies = sword_fixture::population(back ? 180.f : 0.f);
        if (fatal) sword_fixture::weaken(zombies);
        viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
        viewer::SwordMelee sword; viewer::SwordCombat combat;
        sword.trigger(true); sword.drag({back ? 40.f : -40.f, 0}); sword.update(1);
        combat.update(sword, camera, 1.27, 1.27, world, &zombies, nullptr);
        const auto& instance = zombies.instances[0];
        require(instance.severedJoint == -1 && instance.ragdoll == fatal,
                "First torso contact must damage immediately, before the joint reaches the blade");
        if (!fatal) require(zombies.damage().injury(0) && std::abs(zombies.damage().injury(0)->health - .8f) < 1e-6f,
                            "A sword cut must apply ordinary torso damage only once");
        const auto handle = instance.ragdollHandle, version = instance.ragdollPoseVersion;
        const auto bursts = zombies.bloodMist().recent(1.27).size();
        if (fatal) zombies.update(1.f / 120);
        combat.update(sword, camera, 1.40, 1.40, world, &zombies, nullptr);
        require(instance.ragdoll && instance.severedJoint == 0,
                "A later shoulder contact must sever after a torso hit from either side");
        require(!zombies.damage().injury(0) && zombies.bloodMist().recent(1.40).size() == bursts + 1 &&
                zombies.bloodMist().recent(1.40).back().size == viewer::BloodMistSize::medium,
                "Severing must create blood feedback without another ordinary hit");
        if (fatal) require(instance.ragdollHandle == handle && instance.ragdollPoseVersion > version && zombies.ragdollCount() == 1,
                           "A fatal first hit must retain its corpse rig and publish the later sever");
        const auto severedVersion = instance.ragdollPoseVersion;
        combat.update(sword, camera, 2, 2, world, &zombies, nullptr);
        require(instance.severedJoint == 0 && instance.ragdollPoseVersion == severedVersion,
                "The later elbow must not sever a second joint during the same cut");
        sword.trigger(false); sword.trigger(true); sword.drag({40, 0}); sword.update(3);
        combat.update(sword, camera, 3.4, 3.4, world, &zombies, nullptr);
        require(instance.ragdollPoseVersion == severedVersion, "A fresh cut must not acquire an existing corpse");
    }
}

void cancelAfterBody() {
    auto zombies = sword_fixture::population();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
    viewer::SwordMelee sword; viewer::SwordCombat combat;
    sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
    combat.update(sword, camera, 1.27, 1.27, world, &zombies, nullptr);
    sword.cancel();
    combat.update(sword, camera, 1.4, 1.4, world, &zombies, nullptr);
    require(!zombies.instances[0].ragdoll && zombies.instances[0].severedJoint == -1,
            "Cancelling after body damage must stop further joint checks");
}

void finiteBladeQueries() {
    auto zombies = sword_fixture::population();
    auto& joints = zombies.dismembermentAssets[0].joints;
    joints.resize(1);
    joints[0].bone = 1; joints[0].part = viewer::RagdollPart::torso;
    joints[0].center = {0, .39f, -1};
    zombies.rebuildSpatialIndex();
    const glm::vec3 start(0, 1.44f, 0), end(0, 1.44f, -1.1f);
    const auto bullet = zombies.traceShot(0, zombies.instances[0], start, {0, 0, -1}, 1);
    const auto blade = zombies.traceMeleeBody(0, start, end, 1);
    require(bullet && bullet->claim.joint == 0 && bullet->distance > glm::distance(start, end),
            "Bullet tracing must retain its existing joint precedence");
    require(blade && blade->claim.joint == -1 && !zombies.traceMeleeJoint(0, start, end, 1),
            "A joint beyond the blade must neither sever nor hide an in-range body hit");
    const glm::vec3 center(0, 1.44f, -2.25f);
    const auto inside = zombies.traceMeleeJoint(0, center, center + glm::vec3(.001f, 0, 0), 1);
    require(inside && inside->distance == 0, "A short blade segment inside a joint must count as contact");
    require(!zombies.traceMeleeJoint(0, start, start, 1), "A zero-length blade query must be ignored");
}

void wallAfterBody() {
    auto zombies = sword_fixture::population();
    viewer::Model model; viewer::Primitive wall;
    for (const glm::vec3 point : {glm::vec3(-.1f, 0, 0), {-.1f, 3, 0}, {-.1f, 3, -3}, {-.1f, 0, -3}}) {
        viewer::Vertex vertex; vertex.position = point; wall.vertices.push_back(vertex);
    }
    wall.indices = {0, 1, 2, 0, 2, 3}; model.primitives.push_back(wall); model.draws.emplace_back();
    const viewer::CollisionWorld world(model);
    viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
    viewer::SwordMelee sword; viewer::SwordCombat combat;
    sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
    combat.update(sword, camera, 1.4, 1.4, world, &zombies, nullptr);
    require(!zombies.instances[0].ragdoll && zombies.damage().injury(0) &&
            std::abs(zombies.damage().injury(0)->health - .8f) < 1e-6f,
            "An exposed torso hit must not allow severing a joint behind a wall");
}

void corpseMovementAndLifetime() {
    const viewer::CollisionWorld world(viewer::Model{});
    for (const bool cancel : {false, true}) {
        auto zombies = sword_fixture::population(); sword_fixture::weaken(zombies);
        viewer::Camera camera; camera.setPosition({0, 1.5f, 0}); camera.setOrientation(-90, 0);
        viewer::SwordMelee sword; viewer::SwordCombat combat;
        sword.trigger(true); sword.drag({-40, 0}); sword.update(1);
        combat.update(sword, camera, 1.27, 1.27, world, &zombies, nullptr);
        require(zombies.instances[0].ragdoll && zombies.instances[0].severedJoint == -1,
                "The initial body hit must create an intact corpse");
        if (cancel) {
            sword.cancel(); combat.update(sword, camera, 1.4, 1.4, world, &zombies, nullptr);
            sword.trigger(false); sword.trigger(true); sword.drag({-40, 0}); sword.update(2);
            combat.update(sword, camera, 2.4, 2.4, world, &zombies, nullptr);
        } else {
            zombies.translateRagdoll(0, {3, 0, 0});
            combat.update(sword, camera, 1.4, 1.4, world, &zombies, nullptr);
        }
        require(zombies.instances[0].severedJoint == -1,
                "Joint checks must follow the physical corpse and expire with the owning cut");
    }
}
}
int main() {
    try { gestures(); heldSwings(); scaledTiming(); thrustGestures(); geometryAndItem(); contacts(); bodyThenJoint(); cancelAfterBody();
        finiteBladeQueries(); wallAfterBody(); corpseMovementAndLifetime(); dogQueries(); swordDogs(); itemDamagePolicy();
        std::cout << "Sword gesture, geometry and contact checks passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
