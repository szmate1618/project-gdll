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
const PlayerGaits& clips() {
    static const PlayerGaits library(VIEWER_PLAYER_GAITS);
    return library;
}
Model room(float wallZ, float wallHeight = 3) {
    Model model;
    model.materials.push_back({});
    interior_fixture::quad(model, {-6,0,-6}, {-6,0,6}, {6,0,6}, {6,0,-6}, "terrain");
    if (wallZ != 0)
        interior_fixture::quad(model, {-3,0,wallZ}, {3,0,wallZ}, {3,wallHeight,wallZ}, {-3,wallHeight,wallZ},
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
    explicit Fixture(float z = -1, float wallZ = 0, float wallHeight = 3) : model(room(wallZ, wallHeight)), world(model) {
        player.grounded = true;
        zombies.assets.emplace_back();
        zombies.instances.emplace_back();
        auto& zed = zombies.instances[0];
        zed.transform = zed.restRoot = zed.restTransform = glm::translate(glm::mat4(1), {0,0,z});
        zombies.setPerceptionEnabled(false);
        zombies.rebuildSpatialIndex();
    }
    float z() const { return zombies.instances[0].restRoot[3].z; }
    // Replace the large fallback torso with one isolated anatomical target.
    void target(float y, float radius, bool head = false) {
        zombies.assets[0].skeleton.push_back({"target"});
        const glm::vec3 center(.045f, y, 0);
        zombies.capsuleAssets.emplace_back().capsules.push_back({0, center, center, radius, head});
        zombies.rebuildSpatialIndex();
    }
    bool start(float pitch = -30) {
        return kick.start(player.exertion, player, 0, pitch, clips(), world);
    }
    std::optional<KickContact> step(double time) { return kick.update(time, player, world, &zombies, 0); }
    void advance(int frames) {
        for (int i = 0; i < frames; ++i) zombies.updateBehavior(1.f / 60, {}, world, 0);
    }
};

void timingAndPush() {
    Fixture f;
    require(f.start() && std::abs(f.player.exertion.stamina - .92f) < .00001f, "Wrong stamina charge");
    require(!f.step(.24) && !f.zombies.damage().injury(0), "Windup dealt damage");
    const auto hit = f.step(.26);
    require(hit && hit->hit && f.zombies.instances[0].staggered(), "Extension did not stagger the target");
    const auto* injury = f.zombies.damage().injury(0);
    require(injury && std::abs(injury->health - .86f) < .0001f && !f.step(.27) && f.kick.hitEvents() == 1,
            "One kick must register exactly one blunt hit");
    f.advance(1);
    require(f.z() < -1 && f.z() > -1.3f, "Shove must begin gradually");
    f.advance(14);
    require(std::abs(f.z() + 2.25f) < .002f, "Default shove must travel 1.25 m on open ground");
    f.advance(23);
    std::vector<std::size_t> living;
    f.zombies.queryLivingNear({0,0,-2.25f}, .05f, living);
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
    f.player.exertion.stamina = .075f;
    require(f.start() && f.player.exertion.stamina == 0 && std::abs(f.player.exertion.strain-.002f)<1e-6f,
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
    f.player.attributes.setLowerBodyMuscleMass(.5f);
    const auto light = kickProfile(f.player);
    f.player.attributes.setLowerBodyMuscleMass(2);
    const auto strong = kickProfile(f.player);
    require(std::abs(light.damage - .105f) < 1e-5f && std::abs(strong.damage - .21f) < 1e-5f &&
            std::abs(light.pushMeters - 1.082532f) < 1e-5f && std::abs(strong.pushMeters - 1.530931f) < 1e-5f &&
            light.stamina == normal.stamina && strong.stamina == normal.stamina,
            "Leg strength must scale damage with work and shove with speed at the same kick cost");
    Fixture change;
    change.player.attributes.setLowerBodyMuscleMass(2);
    require(change.start(), "Strong kick rejected");
    change.player.attributes.setLowerBodyMuscleMass(.5f);
    require(change.step(.26).value().hit && change.zombies.damage().injury(0) &&
            std::abs(change.zombies.damage().injury(0)->health - .79f) < 1e-5f,
            "Changing strength during windup must leave the active kick alone");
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
    const auto model = room(0);
    const CollisionWorld world(model);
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
        playerRig::applyKick(pose, {kickImpactSeconds, right}, world);
        const auto& boot = pose.legs[right];
        require(boot.ankle.y > 1 && boot.ankle.z < -.7f && pose.legs[!right].ankle == rest.legs[!right].ankle,
                "The striking foot must extend in front of the planted leg");
        require(std::abs(glm::distance(boot.hip, boot.knee) -
                glm::distance(rest.legs[right].hip, rest.legs[right].knee)) < .0001f, "Kick stretched the thigh");
    }
}

void blendedMotion() {
    Fixture f;
    PlayerLocomotion motion(clips());
    motion.reset(f.player, f.world);
    const auto sample = [&](float pitch, float time, bool right = true) {
        f.kick.cancel();
        f.player.exertion = {};
        require(f.start(pitch), "Aimed kick rejected");
        auto kick = f.kick.pose(time);
        kick.right = right;
        auto pose = motion.pose();
        playerRig::applyKick(pose, kick, f.world);
        const auto& boot = pose.legs[right];
        require(pose.legs[!right].ankle == motion.pose().legs[!right].ankle &&
                std::abs(glm::distance(boot.hip, boot.knee) - .43f) < .0001f &&
                std::abs(glm::distance(boot.knee, boot.ankle) - .43f) < .0001f,
                "Aimed kick slid the support or stretched a leg");
        const playerRig::Side side(right);
        const auto skin = playerSkinMatrices(pose)[side.foot];
        for (auto corner : playerSoleCorners) {
            const auto rendered = skin * glm::vec4(side.ankle + corner - glm::vec3(0,.085f,0), 1);
            require(glm::distance(rendered, playerRig::soleFrame(boot.foot) * glm::vec4(corner, 1)) < .0001f,
                    "Foot collision detached from the rendered sole");
        }
        return boot;
    };
    // Reference positions from the original waist kick on the standing rig.
    for (float pitch : {-25.f, -32.f, -40.f}) {
        require(glm::distance(sample(pitch, .20f).ankle, glm::vec3(.048894f,.823715f,-.748633f)) < .0001f &&
                glm::distance(sample(pitch, .25f).ankle, glm::vec3(.048894f,1.13011f,-.834661f)) < .0001f &&
                glm::distance(sample(pitch, .42f).ankle, glm::vec3(.053259f,.566985f,-.43603f)) < .0001f,
                "The old waist chamber, extension or recovery changed");
    }
    for (bool right : {true, false}) {
        const auto high = sample(0, .25f, right);
        const auto stomp = sample(-85, .25f, right);
        require(sample(0,.17f,right).knee.y > 1.2f && high.ankle.y > 1.5f &&
                sample(0,.33f,right).ankle.y < .9f && sample(-30,.33f,right).ankle.y > 1.f,
                "Head-height strike must chamber high and snap back immediately");
        require(std::abs(stomp.foot.sole.y) < .001f && stomp.foot.normal.y > .99f &&
                sample(-85,.17f,right).foot.sole.y > .4f && std::abs(stomp.ankle.z) < .35f,
                "Stomp did not descend onto a flat sole near the player");
    }
    auto previous = sample(0,.25f).ankle;
    for (int degree = 1; degree <= 89; ++degree) {
        const auto next = sample(-degree,.25f).ankle;
        require(next.y <= previous.y + .001f && glm::distance(previous, next) < .09f,
                "Vertical aim jumped or reversed between kicks");
        previous = next;
    }
}

void aimedContacts() {
    for (float pitch : {0.f, -30.f, -85.f}) {
        Fixture head(-.78f), floor(-.32f);
        head.target(1.65f, .05f, true);
        floor.target(.09f, .04f);
        require(head.start(pitch) && floor.start(pitch), "Could not start aimed contacts");
        for (int i = 1; i < 15; ++i) require(!head.step(i / 60.), "Early snap hit");
        const auto high = head.step(.25);
        const auto low = floor.step(.31); // Cross the whole descent in one tick.
        require(high && high->hit == (pitch == 0) && low && low->hit == (pitch == -85),
                "Boot struck the wrong height, missed the snap, or skipped a stomp");
        if (high->hit)
            require(high->point.y > 1.59f && std::abs(head.zombies.damage().injury(0)->health - .72f) < .001f,
                    "Head contact did not use anatomical damage");
        if (low->hit) require(low->point.y < .14f, "Stomp hit above the ground target");
        head.advance(18);
        floor.advance(18);
        require(head.z() == -.78f && floor.z() == -.32f && !head.step(.45) && !floor.step(.45),
                "A snap or stomp shoved the target or hit again on recoil");
    }
    // The toe bows out beyond both endpoints of the striking interval.
    Fixture edge(-.997f);
    edge.target(1.125f, .004f);
    require(edge.start() && edge.step(.26)->hit, "Linear endpoint sweep missed the curved toe path");
    Fixture offPath(-.99f);
    offPath.target(1.65f, .04f, true);
    require(offPath.start(0) && !offPath.step(.25)->hit, "High kick reached past the boot");
    // The same target comes into range by walking forward during windup.
    for (int rate : {30, 60, 120}) {
        Fixture walking(-.99f);
        walking.target(1.65f, .04f, true);
        walking.player.horizontalVelocity = {0, -.88f};
        require(walking.start(0), "Walking snap rejected");
        std::optional<KickContact> hit;
        for (int frame = 1; frame <= (rate + 3) / 4; ++frame) {
            walking.player.feet.z = -.88f * frame / rate;
            hit = walking.step(double(frame) / rate);
        }
        require(hit && hit->hit && hit->point.z < -.94f, "Kick sweep failed to follow the walking player");
    }
    Fixture partial(-.9f);
    require(partial.start(-15) && partial.step(.25)->hit, "Intermediate kick did not connect");
    partial.advance(16);
    require(std::abs(partial.z() + 1.525f) < .002f, "Intermediate kick did not blend push distance");
    Fixture blocked(-.78f, -.40f);
    require(blocked.start(0) && !blocked.step(.25)->hit, "High kick went through a wall");
    Fixture over(-.825f, -.78f, 1.02f);
    over.target(1.65f, .035f, true);
    require(!over.world.clearShot({0,1,0}, {0,1,-.825f}) && over.start(0) && over.step(.25)->hit,
            "A barrier below the snap intercepted the raised boot");
    Fixture lowWall(-.32f, -.18f, .65f);
    lowWall.target(.09f, .04f);
    require(lowWall.start(-85) && !lowWall.step(.25)->hit && !lowWall.step(.66) &&
            !lowWall.kick.pose(.66).active() && lowWall.player.feet == glm::vec3(0),
            "Obstructed stomp hit through a low wall or failed to recover in place");
    Fixture fallen(-2);
    require(fallen.zombies.knockDown(0, {}, 0), "Could not set up a loose body");
    fallen.zombies.translateRagdoll(0, {-.07f, 0, 1.69f});
    require(fallen.start(-85) && fallen.step(.25)->hit && !fallen.step(.3) &&
            fallen.zombies.instances[0].ragdoll && !fallen.zombies.damage().injury(0),
            "Stomp must hit the loose limb at its current position without damaging a corpse");
}
void raisedStomp() {
    auto model = room(0);
    interior_fixture::quad(model, {-1,.18f,-1}, {-1,.18f,-.175f}, {1,.18f,-.175f}, {1,.18f,-1}, "terrain");
    interior_fixture::bounds(model);
    const CollisionWorld world(model);
    FPSState player;
    player.grounded = true;
    PlayerLocomotion motion(clips());
    motion.reset(player, world);
    for (int tick = 17; tick <= 45; ++tick) {
        auto pose = motion.pose();
        playerRig::applyKick(pose, {tick * .01f, true, -1}, world);
        const auto& boot = pose.legs[1];
        require(boot.foot.sole.y >= .1799f, "Stomp penetrated a raised step");
        if (tick == 25)
            require(std::abs(boot.foot.sole.y - .18f) < .0001f &&
                    std::abs(glm::distance(boot.knee, boot.ankle) - .43f) < .0001f,
                    "Stomp did not plant on the higher tread");
    }
}
} // namespace
int main() {
    try {
        timingAndPush(); limitsAndContacts(); requirementsAndPower(); animatedLegs();
        blendedMotion(); aimedContacts(); raisedStomp();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
