#include "zombie_active_attack_fixture.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "simulation_clock.hpp"
#include "zombie_animation.hpp"
#include "zombie_melee_attack.hpp"
#include "interior_fixture.hpp"
#include <box3d/box3d.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model ground() {
    viewer::Model model; model.materials.push_back({});
    interior_fixture::quad(model, {-5, 0, -5}, {-5, 0, 5}, {5, 0, 5}, {5, 0, -5}, "terrain");
    interior_fixture::bounds(model); return model;
}
struct Fixture {
    viewer::Model model = ground();
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::CollisionWorld collision{model, {}};
    viewer::PhysicsScene scene{physics, collision, model.boundsMin, model.boundsMax};
    viewer::ZombieLayer zombies;
    viewer::ZombiePlayer player{{0, 0, .85f}, 1.7f, 1.8f, 7};
    int hits = 0;
    Fixture() {
        viewer::SimulationClock::instance().reset();
        zombies.attachPhysics(physics); zombies.assets.push_back(zombie_attack_fixture::humanoid());
        zombies.instances.emplace_back(); zombies.setPerceptionEnabled(true); zombies.setPerceptionStaggering(false);
        zombies.rebuildSpatialIndex();
        auto& behavior = zombies.behaviors.create(0, 0, {});
        behavior.state = viewer::ZombieState::chasing;
    }
    void step() {
        auto& clock = viewer::SimulationClock::instance(); clock.advance(1./60);
        zombies.updateBehavior(1.f/60, player, collision, clock.seconds());
        for (const auto& hit : zombies.attackHits()) { require(hit.player == 7 && hit.damage == .1f, "Incorrect physical damage"); ++hits; }
        zombies.prepareAttackPhysics(scene); physics->step(1.f/60); zombies.synchronizePhysics();
    }
    glm::vec3 hand() const {
        const auto& z = zombies.instances[0]; const auto& a = zombies.assets[0];
        return glm::vec3(z.transform * z.ragdollBones.at(11) * glm::inverse(a.skeleton[11].inverseBind)[3]);
    }
};
void movingTargetsAndLifecycle() {
    Fixture f;
    f.step();
    const auto& z = f.zombies.instances[0];
    require(z.activeRagdoll && !z.ragdoll && z.physicsRagdoll && f.zombies.ragdollCount() == 0,
        "An attack must remain living and own a temporary physics rig");
    require(f.zombies.behaviors.contains(0), "Physical activation removed the living behavior");
    const auto first = f.hand();
    float farthest = first.z;
    for (int tick = 1; tick < 59; ++tick) {
        f.step();
        require(!z.ragdoll, "An attacking zombie died during its own swing");
        if (z.activeRagdoll) {
            const auto hand = f.hand(); farthest = std::max(farthest, hand.z);
            require(std::isfinite(glm::length(hand)) && glm::length(glm::vec3(z.restRoot[3])) < .001f,
                "The supported attack moved its root or produced a non-finite pose");
            const auto pose = viewer::sampleZombiePose(f.zombies.assets[0], z, 0);
            require(glm::distance(glm::vec3(z.restTransform * pose[11][3]), hand) < .0001f,
                "Shooting sampled an authored pose instead of the solved hand");
        }
    }
    require(farthest > first.z + .4f, "Moving animation targets failed to drive the dynamic arm");
    require(f.hits == 1, "A physical swipe must injure exactly once");
    f.zombies.setPerceptionEnabled(false);
    require(!z.activeRagdoll && !z.physicsRagdoll && !z.ragdoll && z.ragdollBones.empty(),
        "Cancelling an attack leaked its pose or changed the zombie into a corpse");
    const auto released = b3World_GetCounters(f.physics->id()).bodyCount;
    require(released <= 2, "Cancelling an attack leaked physical bodies/floor");
    f.zombies.setPerceptionEnabled(true);
    bool restarted = false;
    for (int i = 0; i < 150; ++i) { f.step(); restarted |= z.activeRagdoll && z.attackRevision > 1; }
    require(restarted && f.hits > 1, "A living attacker could not resume repeated attacks");
}
void committedSwipeHeight() {
    // Both players are crouched by contact. Only the second player was
    // standing when the first swing started.
    for (const int duckAt : {0, 10}) {
        Fixture f;
        const auto root = f.zombies.instances[0].restRoot;
        for (int tick = 0; tick < 160; ++tick) {
            if (tick == duckAt) {
                f.player.height = 1.1f;
                f.player.eyeHeight = 1.f;
            }
            f.step();
            if (tick == 70)
                require(f.hits == (duckAt ? 0 : 1), "A committed swing must allow a late duck");
        }
        require(f.hits == (duckAt ? 1 : 2), "The next hand must aim at the crouched player");
        require(f.zombies.instances[0].restRoot == root, "A low swipe moved the zombie's feet");
    }

    Fixture f;
    auto& z = f.zombies.instances[0];
    const auto& model = f.zombies.assets[0];
    viewer::ZombieLunge cycle;
    f.player.feet.y = -.25f;
    require(viewer::beginZombieMeleeAttack(cycle, z, model, f.player, 0) && cycle.swingPitch > 0,
            "A player on a lower step should draw a downward swipe");
    viewer::cancelZombieLunge(cycle, 0, &z);
    require(viewer::beginZombieDoorAttack(cycle, z, model, {0, 0, .8f}, 2) && cycle.swingPitch == 0,
            "A door strike must not inherit a previous player's height");
}

void enterFromLocomotionPose(bool published) {
    Fixture f;
    auto& asset = f.zombies.assets[0];
    asset.runClip = viewer::BakedAnimationClip{"running", 1, 2, 2, asset.boneFrames};
    const auto pivot = glm::vec3(asset.skeleton[3].referenceWorld[3]);
    const auto rotation = glm::translate(glm::mat4(1), pivot) *
        glm::rotate(glm::mat4(1), -.7f, glm::vec3(0, 1, 0)) * glm::translate(glm::mat4(1), -pivot);
    for (int frame = 0; frame < 2; ++frame)
        for (int bone : {3, 4, 11})
            asset.runClip->boneFrames[frame * asset.skeleton.size() + bone] = rotation * asset.skeleton[bone].referenceWorld;
    auto& instance = f.zombies.instances[0]; instance.walking = instance.running = true;
    if (published) { instance.displayedAnimationFrame = .5f; instance.displayedAnimationClip = 2; }
    const auto entry = viewer::sampleZombiePose(asset, instance, 0);
    f.zombies.updateBehavior(1.f / 60, f.player, f.collision, 1.f / 60);
    require(instance.activeRagdoll, "Nearby pursuit did not start an attack");
    require(instance.activationPose == entry, "Attack activation discarded the prior running pose");
    const auto actual = viewer::sampleZombiePose(asset, instance, 0);
    for (std::size_t bone = 0; bone < entry.size(); ++bone)
        require(glm::distance(glm::vec3(actual[bone][3]), glm::vec3(entry[bone][3])) < .002f,
            "A physical attack snapped to the first authored attack frame");
}
void physicalObstacleAndDeath() {
    Fixture f;
    auto body = b3DefaultBodyDef(); body.position = {0, 1.4f, .45f};
    const auto wall = b3CreateBody(f.physics->id(), &body);
    auto shape = b3DefaultShapeDef(); shape.filter.maskBits = viewer::zombieAttackBodyCategory;
    const auto box = b3MakeBoxHull(1, .7f, .06f); b3CreateHullShape(wall, &shape, &box.base);
    // This blocker exists only in Box3D. Authored-path hit traces cannot see it.
    for (int i = 0; i < 55; ++i) f.step();
    require(f.hits == 0, "Damage followed the authored hand through a physical blocker");
    const auto& z = f.zombies.instances[0];
    require(z.activeRagdoll, "Physical obstruction destroyed the living attack");
    const auto before = f.hand(); const auto handle = z.ragdollHandle;
    require(f.zombies.knockDown(0, {}, 55./60), "An attacking zombie could not be killed");
    require(z.ragdoll && !z.activeRagdoll && z.ragdollHandle == handle && f.zombies.ragdollCount() == 1,
        "Death failed to release and retain the active physical rig");
    require(glm::distance(before, f.hand()) < .0002f, "Death snapped away from the solved attack pose");
    require(!f.zombies.behaviors.contains(0), "A dead active attacker retained its behavior");
    b3DestroyBody(wall);
}
void impulsesDeflectLivingArms() {
    Fixture reference, struck;
    for (int tick = 0; tick < 20; ++tick) { reference.step(); struck.step(); }
    const auto point = struck.hand();
    const auto& z = struck.zombies.instances[0];
    const auto swing = z.attackRevision;
    const auto handle = z.ragdollHandle;
    require(struck.zombies.meleeHit(0, {0, 0, -8}, point, 20./60, struck.player.id),
        "Living attack rejected a physical impulse");
    reference.step(); struck.step();
    require(glm::distance(reference.hand(), struck.hand()) > .005f,
        "A driven arm ignored a physical impulse and snapped directly to animation");
    require(z.staggered() && !z.ragdoll && z.ragdollHandle == handle && z.attackRevision > swing,
        "Punching during a swing must interrupt it on the existing physical body");
    const int hits = struck.hits;
    // At 8 N s the stagger lasts 0.43 s. Check the last full tick.
    for (int tick = 0; tick < 24; ++tick) struck.step();
    require(z.staggered() && struck.hits == hits, "The interrupted swing still damaged the player");
    for (int tick = 0; tick < 65 && hits == struck.hits; ++tick) struck.step();
    require(struck.hits > hits && z.attackClip == 2, "A fresh swing must hit after the stagger");
}
void staggerThenPursue() {
    Fixture f;
    f.player.feet.z = 2.5f;
    f.step();
    const auto& z = f.zombies.instances[0];
    require(z.walking && !z.activeRagdoll, "Punch fixture needs a moving pursuer");
    const auto root = z.restRoot;
    const auto chest = glm::vec3(root[3]) + glm::vec3(0, 1.35f, 0);
    require(f.zombies.applyBluntHit({}, chest, {0, 0, -1}, .25f, 0, f.collision), "Fixture injury failed");
    require(f.zombies.meleeHit(0, {0, 0, -10}, chest, 0, f.player.id), "A moving zombie ignored the punch");
    std::vector<std::size_t> living;
    f.zombies.queryLivingNear(glm::vec3(root[3]), .1f, living);
    require(living == std::vector<std::size_t>{0} && f.zombies.ragdollCount() == 0 &&
            f.zombies.behaviors.contains(0) && !z.ragdoll && z.staggered() && !z.walking && !z.running,
        "The punch must preserve living membership and pause pursuit");
    const auto hand = f.hand();
    const auto revision = z.attackRevision;
    float recoil = 0;
    for (int tick = 0; tick < 24; ++tick) {
        f.step();
        recoil = std::max(recoil, glm::distance(hand, f.hand()));
    }
    require(recoil > .001f && z.restRoot == root, "The punch must physically deflect the planted rig");
    require(f.zombies.meleeHit(0, {0, 0, -4}, chest, 0, f.player.id), "A second punch was ignored");
    // A lighter follow-up gives another 0.31 s of interruption.
    for (int tick = 0; tick < 18; ++tick) f.step();
    require(z.staggered() && z.attackRevision == revision && z.restRoot == root && !f.hits,
        "A second punch should extend the stagger without replacing the body");
    for (int tick = 0; tick < 12; ++tick) f.step();
    require(z.walking && z.restRoot[3].z > root[3].z + .1f && !z.hasPhysicalPose() &&
            !z.physicsRagdoll && z.ragdollBones.empty() && z.activationPose.empty(),
        "Recovery must release the rig and restart pursuit");
    const auto* injury = f.zombies.damage().injury(0);
    require(injury && injury->health == .75f, "Staggering changed the existing injury");
    f.player.feet.z = z.restRoot[3].z + .85f;
    for (int tick = 0; tick < 60 && !f.hits; ++tick) f.step();
    require(f.hits == 1 && z.attackRevision > revision, "The recovered zombie must attack again in reach");
}
void shoveMovesSkinOnce() {
    Fixture f;
    const auto& z = f.zombies.instances[0];
    require(f.zombies.meleeHit(0, {0,0,-12}, {0,1,0}, 0, f.player.id, {0,0,-1.5f}),
            "Shove did not start a stagger");
    const auto hand = f.hand();
    const auto feet = glm::vec3(z.restRoot[3]);
    // Skip the physics solve to isolate translation from impact deflection.
    f.zombies.updateBehavior(.125f, f.player, f.collision, 0);
    f.zombies.synchronizePhysics();
    const auto delta = glm::vec3(z.restRoot[3]) - feet;
    require(delta.z < -1 && glm::distance(f.hand() - hand, delta) < .001f,
            "Living shove must move the skeleton exactly once with the actor");
}
void lethalHitDuringStagger() {
    Fixture f;
    const auto& z = f.zombies.instances[0];
    require(f.zombies.meleeHit(0, {0, 0, -8}, {0, 1.35f, 0}, 0), "Failed to start stagger");
    f.step();
    const auto handle = z.ragdollHandle;
    const auto hand = f.hand();
    require(f.zombies.applyBluntHit({}, {0, 1.2f, 0}, {0, 0, -1}, 1, 0, f.collision),
        "A staggered zombie must remain vulnerable to lethal damage");
    require(z.ragdoll && !z.activeRagdoll && z.ragdollHandle == handle && glm::distance(hand, f.hand()) < .0002f,
        "A lethal hit must preserve the solved pose and release the supports");
    for (int tick = 0; tick < 60; ++tick) f.step();
    require(z.ragdoll && f.zombies.ragdollCount() == 1 && !f.zombies.behaviors.contains(0) && !f.hits,
        "A stale recovery timer revived a corpse");
}
void preparedAssets(const std::filesystem::path& directory) {
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.path().extension() != ".glb") continue;
        Fixture f;
        auto loaded = viewer::loadZombieLayer(entry.path(), {glm::mat4(1)});
        loaded.attachPhysics(f.physics); loaded.setPerceptionEnabled(true); loaded.setPerceptionStaggering(false);
        loaded.releaseAnimationVertices();
        f.zombies = std::move(loaded);
        f.player.feet.z = 1;
        auto& behavior = f.zombies.behaviors.create(0, 0, {});
        behavior.state = viewer::ZombieState::chasing;
        bool left = false, right = false;
        for (int tick = 0; tick < 380; ++tick) {
            f.step(); const auto& z = f.zombies.instances[0];
            left |= z.activeRagdoll && z.attackClip == 1;
            right |= z.activeRagdoll && z.attackClip == 2;
        }
        if (!left || !right || f.hits < 2)
            throw std::runtime_error("Prepared physical attacks failed: " + entry.path().string() +
                " hits=" + std::to_string(f.hits));
        std::cout << entry.path().filename().string() << ": both physical attacks hit\n";
    }
}
}
int main(int argc, char** argv) {
    try { enterFromLocomotionPose(false); enterFromLocomotionPose(true);
        movingTargetsAndLifecycle(); committedSwipeHeight(); physicalObstacleAndDeath(); impulsesDeflectLivingArms();
        staggerThenPursue(); shoveMovesSkinOnce(); lethalHitDuringStagger();
        if (argc > 1) preparedAssets(argv[1]);
        std::cout << "Living active ragdoll drives, physical contacts, damage, cancellation and death passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
