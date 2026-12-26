#include "player_kick.hpp"
#include "player_body_ik.hpp"
#include "fps_controller.hpp"
#include "interior_fixture.hpp"
#include "zombie_layer.hpp"
#include "collision_world.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
Model room(float wallZ) {
    Model model;
    model.materials.push_back({});
    interior_fixture::quad(model, {-6,0,-6}, {-6,0,6}, {6,0,6}, {6,0,-6}, "terrain");
    if (wallZ != 0)
        interior_fixture::quad(model, {-3,0,wallZ}, {3,0,wallZ}, {3,3,wallZ}, {-3,3,wallZ},
                               "building_test_walls", glm::mat4(1), true); // Collidable building shell.
    interior_fixture::bounds(model);
    return model;
}
struct Fixture {
    Model model;
    CollisionWorld world;
    ZombieLayer zombies;
    FPSState player;
    PlayerKick kick;
    explicit Fixture(float z = -1, float wallZ = 0) : model(room(wallZ)), world(model) {
        player.grounded = true;
        zombies.assets.emplace_back();
        zombies.instances.emplace_back();
        auto& zed = zombies.instances[0];
        zed.transform = zed.restRoot = zed.restTransform = glm::translate(glm::mat4(1), {0,0,z});
        zombies.setPerceptionEnabled(false);
        zombies.rebuildSpatialIndex();
    }
    float z() const { return zombies.instances[0].restRoot[3].z; }
    bool start() { return kick.start(player.exertion, player, 0); }
    std::optional<KickContact> step(double time) { return kick.update(time, player, world, &zombies, 0); }
    void advance(int frames) {
        for (int i = 0; i < frames; ++i) zombies.updateBehavior(1.f / 60, {}, world, 0);
    }
};

void timingAndPush() {
    Fixture f;
    require(f.start() && std::abs(f.player.exertion.stamina - .915f) < .00001f, "Wrong stamina charge");
    require(!f.step(.24) && !f.zombies.damage().injury(0), "Windup dealt damage");
    const auto hit = f.step(.26);
    require(hit && hit->hit && f.zombies.instances[0].staggered(), "Extension did not stagger the target");
    const auto* injury = f.zombies.damage().injury(0);
    require(injury && std::abs(injury->health - .8f) < .0001f && !f.step(.27) && f.kick.hitEvents() == 1,
            "One kick must register exactly one blunt hit");
    f.advance(1);
    require(f.z() < -1 && f.z() > -1.3f, "Shove must begin gradually");
    f.advance(14);
    require(std::abs(f.z() + 2.5f) < .002f, "Default shove must travel 1.5 m on open ground");
    f.advance(23);
    std::vector<std::size_t> living;
    f.zombies.queryLivingNear({0,0,-2.5f}, .05f, living);
    require(living == std::vector<std::size_t>{0} && !f.zombies.instances[0].hasPhysicalPose(),
            "Stagger must end at the new living position");
}

void limitsAndContacts() {
    for (const float z : {-1.8f, 1.f}) {
        Fixture f(z);
        require(f.start() && !f.step(.25).value().hit && !f.zombies.damage().injury(0), "Out-of-reach kick connected");
    }
    Fixture blocked(-1, -.5f);
    require(!blocked.world.clearShot({0,1,0}, {0,1,-1}), "Kick fixture has no solid wall");
    require(blocked.start() && !blocked.step(.25).value().hit, "Kick passed through a wall");
    Fixture wall(-1, -1.8f);
    require(wall.start() && wall.step(.25).value().hit, "A wall behind the zombie blocked the kick");
    wall.advance(40);
    require(wall.z() < -1.1f && wall.z() > -1.8f, "Shove failed to stop at the wall");
    Fixture crowd;
    auto other = crowd.zombies.instances[0];
    other.transform = other.restTransform = other.restRoot = glm::translate(glm::mat4(1), {0,0,-1.34f});
    crowd.zombies.instances.push_back(other);
    crowd.zombies.rebuildSpatialIndex();
    require(crowd.start() && crowd.step(.25).value().hit && crowd.zombies.damage().injury(0) &&
            !crowd.zombies.damage().injury(1), "Only the first contact may take damage");
    Fixture lethal;
    require(lethal.zombies.applyBluntHit({}, {0,1,-1}, {0,0,-1}, .9f, 0, lethal.world), "Injury failed");
    require(lethal.start() && lethal.step(.25).value().hit, "Lethal kick missed");
    lethal.advance(60);
    require(lethal.zombies.instances[0].ragdoll && lethal.zombies.ragdollCount() == 1,
            "A lethal kick must leave a loose corpse");
}

void requirementsAndPower() {
    Fixture f;
    f.player.exertion.stamina = .08f;
    require(f.start() && f.player.exertion.stamina == 0 && std::abs(f.player.exertion.strain-.00125f)<1e-6f,
            "An exhausted kick must charge only the shortfall to strain");
    const auto strain = f.player.exertion.strain;
    require(!f.start() && f.player.exertion.strain == strain, "A rejected kick added strain");
    f.kick.cancel();
    f.player.exertion = {};
    f.player.stance = PlayerStance::Crouched;
    require(!f.start(), "Crouched player kicked");
    f.player.stance = PlayerStance::Standing;
    require(f.start(), "Standing kick rejected");
    f.player.grounded = false;
    require(!f.step(.12) && !f.kick.pose(.12).active() && !f.start(), "Airborne player kept a kick");
    f.player.grounded = true;
    require(!f.step(.25), "Canceled kick restarted on landing");
    const auto normal = kickProfile(f.player);
    f.player.attributes.setLowerBodyMuscleMass(2);
    const auto strong = kickProfile(f.player);
    require(strong.damage > normal.damage && strong.pushMeters > normal.pushMeters, "Leg strength had no effect");
    f.player.attributes.setLowerBodyMuscleMass(1);
    PlayerHealth health;
    health.addInjury({InjuryBodyPart::RightKnee, InjuryType::Bruise, .01f, .8f, .1f});
    f.player.injuryMovement = playerInjuryMovement(health);
    const auto painful = kickProfile(f.player);
    require(!painful.right && painful.stamina > normal.stamina && painful.pushMeters < normal.pushMeters,
            "A sore right knee must switch feet and reduce support");
    health.attributes().setPainTolerance(1);
    f.player.injuryMovement = playerInjuryMovement(health);
    const auto tolerant = kickProfile(f.player);
    require(tolerant.damage > painful.damage && tolerant.damage < normal.damage, "Pain tolerance was ignored");
    health.addInjury({InjuryBodyPart::LeftAnkle, InjuryType::Bruise, .01f, 0, .9f});
    f.player.injuryMovement = playerInjuryMovement(health);
    const auto weak = kickProfile(f.player);
    require(weak.right && weak.damage < tolerant.damage, "Weakness must impair the striking leg too");
}

void animatedLegs() {
    for (const bool right : {true, false}) {
        PlayerLocomotionPose pose;
        pose.pelvis = {0,.92f,0};
        for (int i = 0; i < 2; ++i) {
            auto& leg = pose.legs[i];
            const float x = i ? .1f : -.1f;
            leg.hip = {x,.92f,0}; leg.knee = {x,.5f,-.04f}; leg.ankle = {x,.08f,0};
            leg.foot.yawDegrees = -90;
        }
        const auto rest = pose;
        playerRig::applyKick(pose, {kickImpactSeconds, right}, -90);
        const auto& boot = pose.legs[right];
        require(boot.ankle.y > 1 && boot.ankle.z < -.7f && pose.legs[!right].ankle == rest.legs[!right].ankle,
                "The striking foot must extend in front of the planted leg");
        require(std::abs(glm::distance(boot.hip, boot.knee) -
                glm::distance(rest.legs[right].hip, rest.legs[right].knee)) < .0001f, "Kick stretched the thigh");
    }
}
} // namespace
int main() {
    try {
        timingAndPush(); limitsAndContacts(); requirementsAndPower(); animatedLegs();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
