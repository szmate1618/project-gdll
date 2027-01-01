#include "zombie_active_attack_fixture.hpp"
#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "simulation_clock.hpp"
#include "zombie_animation.hpp"
#include "zombie_movement.hpp"
#include "zombie_player_collision.hpp"
#include "zombie_door_collision.hpp"
#include "door_layer.hpp"
#include "box_layer.hpp"

#include <box3d/box3d.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
constexpr float dt = 1.f / 60;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Model floorModel() {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-20,0,-20}, {-20,0,20}, {20,0,20}, {20,0,-20}, "terrain");
    interior_fixture::bounds(model);
    return model;
}

struct Fixture {
    Model model = floorModel();
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    CollisionWorld collision{model, {}};
    PhysicsScene scene{physics, collision, model.boundsMin, model.boundsMax};
    ZombieLayer zombies;
    SimulationClock& clock = SimulationClock::instance();
    std::vector<ZombiePlayer> players;
    explicit Fixture(const std::filesystem::path& path = {}) {
        clock.reset();
        if (path.empty()) {
            zombies.assets.push_back(zombie_attack_fixture::humanoid());
            zombies.instances.emplace_back();
        } else {
            zombies = loadZombieLayer(path, {glm::mat4(1)});
            zombies.releaseAnimationVertices();
        }
        zombies.attachPhysics(physics);
        zombies.setPerceptionEnabled(true);
        zombies.setPerceptionStaggering(false);
        zombies.rebuildSpatialIndex();
    }
    ZombieInstance& z() { return zombies.instances.at(0); }
    glm::vec3 pelvis() { return zombies.livingPosition(0); }
    void step(int count = 1) {
        while (count-- > 0) {
            clock.advance(1./60);
            zombies.updateBehaviorForPlayers(dt, players, collision, clock.seconds());
            if (z().downed()) require(zombies.attackHits().empty() && !z().walking && !z().attackClip,
                                    "Downed actor moved or attacked");
            zombies.prepareAttackPhysics(scene);
            zombies.prepareScenePhysics(scene);
            physics->step(dt);
            zombies.synchronizePhysics();
        }
    }
    void fall(glm::vec3 impulse = {0,0,-70}) {
        require(zombies.applyImpact(0, {impulse, {0,1.25f,0}}, clock.seconds()), "Torso hit failed to topple");
        require(z().fallPhase == ZombieFallPhase::falling && z().activeRagdoll &&
                !z().ragdoll && !zombies.ragdollCount(), "Nonlethal fall registered a corpse");
    }
    void until(ZombieFallPhase phase, int limit) {
        while (z().fallPhase != phase && limit-- > 0) step();
        require(z().fallPhase == phase, phase == ZombieFallPhase::rising ?
            "Did not begin rising on clear ground" : "Did not return to standing");
    }
};

void balance() {
    ZombieMomentum low, high, stronger, loose, vertical;
    low.add({}, {{40,0,0}, {0,.3f,0}});
    high.add({}, {{40,0,0}, {0,1.5f,0}});
    stronger.add({}, {{60,0,0}, {0,1.5f,0}});
    loose.add({}, {{80,0,0}, {0,1.5f,0}});
    vertical.add({}, {{0,-200,0}, {0,1,0}});
    require(low.severity() < 1 && high.severity() == 1 && vertical.severity() == 0,
            "Contact height or direction did not affect balance");
    require(high.resistance() > stronger.resistance() && stronger.resistance() > 0 && loose.resistance() == 0,
            "Muscle resistance did not vary with severity");
    low.add({}, {{-40,0,0}, {0,.3f,0}});
    require(low.severity() == 0, "Opposed impulses added in magnitude");
    Fixture f;
    const ZombieImpact hit{{0,0,-35}, {0,1,0}};
    require(!f.zombies.applyImpact(0, hit, 0), "Small impact caused a fall");
    f.step(30);
    require(!f.zombies.applyImpact(0, hit, .5), "Old impulse did not decay");
    f.step();
    require(f.zombies.applyImpact(0, hit, .52), "Consecutive impacts did not combine");
    Fixture opposite;
    const ZombieImpact back{{0,0,35}, {0,1,0}};
    require(!opposite.zombies.applyImpact(0, hit, 0) && !opposite.zombies.applyImpact(0, back, 0) &&
            !opposite.zombies.applyImpact(0, hit, 0), "Canceled momentum remained in the actor's balance");
    Fixture sustained;
    auto bumper = hit;
    bumper.sustained = true;
    for (int i = 0; i < 30; ++i) {
        require(!sustained.zombies.applyImpact(0, bumper, 0), "Continuous pressure accumulated as fresh impacts");
        sustained.step();
    }
}

void recover(const std::filesystem::path& path, glm::vec3 impulse) {
    Fixture f(path);
    auto& z = f.z();
    const auto normalization = glm::inverse(z.restRoot) * z.restTransform;
    require(f.zombies.applyBluntHit({}, {0,1.2f,0}, {0,0,-1}, .25f, 0, f.collision), "Initial injury rejected");
    f.fall(impulse);
    const auto handle = z.ragdollHandle;
    f.step(165);
    const auto pelvis = f.pelvis();
    require(z.downed() && z.ragdollHandle == handle && pelvis.y < .65f, "Rig did not fall freely");
    std::vector<std::size_t> ids;
    f.zombies.queryLivingNear(pelvis, .02f, ids);
    require(ids == std::vector<std::size_t>{0} && f.zombies.physicsSupportPositions().size() == ragdollPartCount,
            "Living queries or streamed support lost the fallen body");
    require(f.zombies.pushLiving(0, {1,0,0}, f.collision) == glm::vec3(0), "Standing push moved the prone body");
    if (!path.empty()) {
        const auto& asset = f.zombies.assets[z.asset];
        const auto chest = glm::vec3(z.transform * sampleZombiePose(asset,z,0).at(asset.ragdollBones[1])[3]);
        auto hit = f.zombies.traceMeleeBody(0, chest + glm::vec3(0,.8f,0), chest - glm::vec3(0,.5f,0), 0);
        require(hit.has_value(), "Anatomical contact missed the fallen chest");
        require(f.zombies.applyBluntHit(hit->claim, chest + glm::vec3(0,.8f-hit->distance,0),
                {0,-1,0}, .1f, 0, f.collision), "Downed zombie did not take damage");
    }
    const auto hp = f.zombies.damage().injury(0)->health;
    f.until(ZombieFallPhase::rising, 150);
    f.step(44);
    const float halfway = f.pelvis().y;
    require(halfway > pelvis.y + .1f && halfway < .95f, "Pelvis did not interpolate through the rise");
    f.step(65);
    require(z.activeRagdoll && z.fallPhase == ZombieFallPhase::rising && z.ragdollHandle == handle,
            "Final hold released too early");
    f.until(ZombieFallPhase::upright, 20);
    require(!z.hasPhysicalPose() && z.ragdollBones.empty() && f.zombies.damage().injury(0)->health == hp &&
            glm::distance(glm::vec3(z.restRoot[3]), glm::vec3(pelvis.x,0,pelvis.z)) < .2f,
            "Recovery lost wounds, kept the rig or teleported to the old root");
    require(glm::distance(glm::vec3(z.restTransform[3]), glm::vec3(z.restRoot * normalization[3])) < .001f,
            "Recovery changed asset placement");
    const auto start = f.pelvis();
    f.players.push_back({start + glm::vec3(0,0,3.8f),1.7f,1.8f,7});
    f.step(60);
    require(f.pelvis().z > start.z + .1f, "Recovered AI failed to pursue a newly visible player");
}

void propContact(bool propHitEvents) {
    for (const float mass : {1.f, 24.f}) {
        Fixture f;
        DoorLayer doors({}, f.physics);
        BoxLayer boxes(f.physics);
        ZombieDoorCollision contacts(f.physics);
        BoxSpawnMotion motion;
        motion.mass = mass;
        motion.velocity = {0,0,-6};
        boxes.add({0,1.3f,.62f}, {.32f,.32f,.32f}, motion);
        // A door or prop without an impact sound must still transfer momentum.
        if (!propHitEvents) b3Shape_EnableHitEvents(boxes.colliderShape(0, 0), false);
        for (int i = 0; i < 6; ++i) {
            contacts.prepare(doors, f.zombies, f.collision, &boxes);
            f.physics->step(dt);
            contacts.resolve(f.zombies, i * dt);
            f.zombies.synchronizePhysics();
            if (f.z().downed()) break;
        }
        require(boxes.velocity(0).z > -4.f, "Moving crate missed the upright collision proxy");
        require(f.z().downed() == (mass > 1), "Moving props ignored transferred momentum");
        if (f.z().downed()) {
            contacts.prepare(doors, f.zombies, f.collision, &boxes);
            require(contacts.count() == 0, "Fallen body kept its upright proxy");
        }
    }
}

void interruptedByObstacle() {
    Fixture f;
    f.fall();
    f.until(ZombieFallPhase::rising, 260);
    const auto destination = f.pelvis() * glm::vec3(1,0,1);
    f.step(25);
    f.players.push_back({destination});
    f.step();
    require(f.z().fallPhase == ZombieFallPhase::falling && f.z().activeRagdoll,
            "A new obstruction did not release the recovering rig");
    f.players.clear();
    f.until(ZombieFallPhase::upright, 360);
}

void recoverBesideWall() {
    Fixture f;
    f.fall();
    f.step(165);
    const auto pelvis = f.pelvis();
    // The fallen rig fits beneath these partitions. Its upright capsule
    // overlaps the left one and cannot fit between the two.
    const float left = pelvis.x - .17f;
    Model partitions;
    partitions.materials.emplace_back();
    const auto addPartition = [&](float x) {
        interior_fixture::quad(partitions, {x,.6f,-3}, {x,.6f,3}, {x,2,3}, {x,2,-3},
                               "building_test_walls", glm::mat4(1), true);
        interior_fixture::bounds(partitions);
    };
    addPartition(left);
    const auto single = partitions;
    addPartition(left + .56f);
    f.collision.setRuntimeGeometry(partitions);
    f.step(90);
    require(f.z().fallPhase == ZombieFallPhase::down, "Stood in or crossed a gap narrower than the body");

    f.collision.setRuntimeGeometry(single);
    require(!zombieStandingFeet(f.pelvis(), f.collision), "Fixture must obstruct the original standing position");
    f.players.push_back({{left + .86f, 0, pelvis.z}});
    f.step(30);
    require(f.z().fallPhase == ZombieFallPhase::down, "Stood through a player beside the wall");
    f.players.clear();
    f.until(ZombieFallPhase::rising, 30);
    f.until(ZombieFallPhase::upright, 130);
    const glm::vec3 feet(f.z().restRoot[3]);
    require(feet.x > left + ZombieCrowd::bodyRadius && zombieStandingFeet(feet, f.collision) &&
            glm::distance(feet, glm::vec3(pelvis.x, 0, pelvis.z)) <= ZombieCrowd::bodyRadius,
            "Recovery must clear the wall on the original side and stay close to the pelvis");
}

void contactMomentum() {
    const glm::vec3 chest(0,1.35f,0);
    Fixture graze;
    require(!graze.zombies.meleeHit(0,{0,0,-1},chest,0) && !graze.z().hasPhysicalPose(),
            "A graze must not interrupt a standing target");
    Fixture planted;
    require(planted.zombies.meleeHit(0,{0,0,-5},chest,0), "Light melee hit failed");
    planted.step(21);
    require(!planted.z().staggered() && std::abs(planted.z().restRoot[3].z)<.001f,
            "A light impact must recover quickly without displacing the feet");
    Fixture heavy;
    require(heavy.zombies.meleeHit(0,{0,0,-20},chest,0), "Heavy melee hit failed");
    heavy.step(21);
    require(heavy.z().staggered() && !heavy.z().downed() && heavy.z().restRoot[3].z<-.2f,
            "Greater horizontal momentum must shove and prolong the stagger");
    Fixture high;
    require(high.zombies.meleeHit(0,{0,0,-30},chest,0) && high.z().downed(),
            "A high melee impact must overturn the target");
    Fixture low;
    require(low.zombies.meleeHit(0,{0,0,-30},{0,.4f,0},0) && !low.z().downed(),
            "The same momentum applied near the feet must have less leverage");
    Fixture world;
    require(!world.zombies.applyImpact(0,{{0,0,-30},chest},0) && !world.z().downed(),
            "World impacts must retain their own knockdown threshold");
}

void lethalPunch() {
    Fixture f;
    const glm::vec3 chest(0,1.35f,0);
    require(f.zombies.applyBluntHit({},chest,{0,0,-1},.95f,0,f.collision) && !f.z().ragdoll,
            "The injured target must still be alive");
    const ZombieImpact punch{{0,0,-10},chest};
    f.zombies.punchHit(0,punch,5,0);
    const auto* injury=f.zombies.damage().injury(0);
    require(f.z().staggered() && !f.z().ragdoll && injury && std::abs(injury->health-.02f)<1e-5f,
            "The first punch must leave the injured target alive with two percent health");
    const auto handle=f.z().ragdollHandle;
    f.zombies.punchHit(0,punch,5,.25);
    require(f.z().ragdoll && !f.z().activeRagdoll && f.z().ragdollHandle==handle &&
            f.zombies.ragdollCount()==1 && !f.zombies.damage().injury(0),
            "A lethal punch must convert the existing rig to one corpse before applying stagger");
}

void interruptions() {
    Fixture f;
    f.players.push_back({{0,0,.85f},1.7f,1.8f,7});
    f.step(10);
    require(f.z().attackClip && f.z().activeRagdoll, "Expected windup");
    const auto handle = f.z().ragdollHandle;
    const auto revision = f.z().attackRevision;
    require(f.zombies.meleeHit(0, {0,0,-65}, {0,1.3f,0}, 0, 7, {0,0,-1.5f}) && f.z().downed() &&
            !f.z().attackClip && f.z().ragdollHandle == handle && f.z().attackRevision != revision,
            "Hit did not interrupt the swing on the same bodies");
    f.players.clear();
    f.step(155);
    f.players.push_back({f.pelvis() * glm::vec3(1,0,1)});
    f.step(70);
    require(f.z().fallPhase == ZombieFallPhase::down, "Stood through an occupied destination");
    f.players.clear();
    f.until(ZombieFallPhase::rising, 60);
    f.step(30);
    const auto risingRevision = f.z().attackRevision;
    require(f.zombies.meleeHit(0, {1,0,0}, f.pelvis(), 0) && f.z().fallPhase == ZombieFallPhase::rising,
            "A light tap canceled the get-up");
    require(f.zombies.meleeHit(0, {105,0,0}, f.pelvis(), 0) && f.z().fallPhase == ZombieFallPhase::falling &&
            f.z().ragdollHandle == handle && f.z().attackRevision != risingRevision, "Strong hit did not release get-up drives");
    f.zombies.setPerceptionEnabled(false);
    f.until(ZombieFallPhase::rising, 350);
    f.step(40);
    require(f.zombies.applyBluntHit({}, f.pelvis(), {1,0,0}, 2, 0, f.collision), "Lethal follow-up rejected");
    f.step(330);
    require(f.z().ragdoll && !f.z().activeRagdoll && !f.z().downed() && f.z().ragdollHandle == handle &&
            f.zombies.ragdollCount() == 1 && !f.zombies.behaviors.contains(0), "Corpse revived or duplicated after get-up");
}
} // namespace

int main(int argc, char** argv) {
    try {
        balance();
        contactMomentum();
        lethalPunch();
        propContact(true);
        propContact(false);
        interruptedByObstacle();
        recoverBesideWall();
        recover({}, {0,0,-70});
        interruptions();
        for (int i = 1; i < argc; ++i) {
            std::cout << "Recovery on " << argv[i] << '\n';
            for (const auto impulse : {glm::vec3(0,0,-55), glm::vec3(0,0,100), glm::vec3(-70,0,0), glm::vec3(100,0,0)})
                recover(argv[i], impulse);
        }
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
