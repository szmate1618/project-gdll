#include "collision_world.hpp"
#include "course.hpp"
#include "player_rig.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using glm::vec3;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

vec3 joint(const PlayerPalette& skin, int index, vec3 point) {
    return vec3(skin[index] * glm::vec4(point, 1));
}

void curbEdges(const CollisionWorld& world) {
    const PlayerGround ground(world);
    const auto at = [](float z) { return vec3(locomotion::terrainSpawn.x, 0, z); };
    // Same approach from toe, heel and the long sides of the shoe.
    for (float yaw : {-90.f, 90.f, 0.f, 180.f}) {
        const auto foot = ground.landing(at(.02f), yaw);
        const float reach = yaw == -90 ? .20f : yaw == 90 ? .07f : .05f;
        require(foot && foot->sole.z > reach && foot->sole.y == 0 && foot->normal.y > .9999f,
                "Shoe intersected or tilted across the curb face");
    }
    require(!ground.landing({24, 1.5f, 0}, -90), "Probe picked the floor below");
    const auto slope = ground.landing({24, .96f, -4.6f}, -70);
    require(slope && slope->normal.z > .56f && slope->normal.z < .59f,
            "Foot lost the steep plane on a diagonal approach");
}

void limping(const PlayerGaits& clips, const CollisionWorld& world, int rate, float speed) {
    for (const int injured : {0, 1}) {
        PlayerHealth health;
        health.addInjury({injured ? InjuryBodyPart::RightKnee : InjuryBodyPart::LeftKnee,
                          InjuryType::Sprain, .1f, 0, 1});
        FPSState state;
        state.grounded = true;
        state.feet = {0, .002f, 24};
        PlayerLocomotion motion(clips);
        const auto shift = [&] {
            state.injuryMovement = playerInjuryMovement(health);
            motion.reset(state, world);
            return (injured ? -1.f : 1.f) * motion.pose().pelvis.x;
        };
        const float full = shift();
        int support[2]{};
        float lean = 0;
        for (int tick = 0; tick < rate * 8; ++tick) {
            const auto before = motion.pose();
            state.feet.z -= speed / rate;
            motion.update(1.f / rate, state, world);
            const auto& pose = motion.pose();
            require(std::abs(pose.speed - speed) < .001f && std::abs(pose.pelvis.z - state.feet.z) < .001f,
                    "Limp changed root travel");
            lean += (injured ? -1.f : 1.f) * pose.pelvis.x;
            for (int i = 0; i < 2; ++i) {
                const auto& leg = pose.legs[i];
                require(glm::distance(leg.hip,leg.ankle) < .861f, "Injured gait exceeded leg reach");
                if (!leg.planted) continue;
                if (before.legs[i].planted)
                    require(leg.foot.sole == before.legs[i].foot.sole, "Limp slid a supporting foot");
                if (tick >= rate) ++support[i];
            }
        }
        require(lean / (8 * rate) > .02f && support[1 - injured] > support[injured] + rate / 3,
                "Limp failed to favor the healthy leg");
        // A sprain heals in 60 awake hours, or 30 hours asleep.
        health.advance(1500, {12, 1200}, false);
        const float half = shift();
        health.advance(750, {12, 1200}, true);
        const float healed = shift();
        require(full > half + .005f && half > healed + .005f &&
                std::abs((half - healed) - .5f * (full - healed)) < .001f,
                "Visual weight transfer did not follow partial and complete healing");
    }
}

void terrain(const PlayerGaits& clips, const CollisionWorld& world, int rate, bool injured = false) {
    FPSController player;
    require(player.spawn(locomotion::terrainSpawn, world), "Terrain spawn failed");
    PlayerLocomotion motion(clips);
    motion.reset(player.movementState(), world);
    bool banked = false, uphill = false, downhill = false, split = false;
    for (int tick = 0; tick < rate * 12; ++tick) {
        const auto before = motion.pose();
        const float dt = 1.f / rate;
        player.update(dt, locomotion::terrainReplay(tick * dt), world);
        auto state = player.movementState();
        // Replay identical controller travel over the curb and both grades.
        if (injured) state.injuryMovement = {.75f, .5f, .5f, 1};
        motion.update(dt, state, world);
        const auto& pose = motion.pose();
        const auto skin = playerSkinMatrices(pose);
        require(!pose.airborne && (pose.legs[0].planted || pose.legs[1].planted),
                "Curb or grade interrupted the supporting foot");
        require(pose.pelvis.y > player.feet().y + .55f && std::abs(pose.pelvis.y - before.pelvis.y) < 5.f * dt,
                "Hips snapped on a grade change");
        const auto up = pose.gait.hips * pose.gait.chest * vec3(0,1,0);
        const auto z = player.feet().z;
        if (z < -2 && z > -2.7f && pose.speed < .01f)
            banked |= pose.legs[0].hip.y > pose.legs[1].hip.y + .008f &&
                      pose.legs[0].foot.normal.x > .25f && pose.pelvis.x < player.feet().x;
        if (z < -4.2f && z > -5.1f) uphill |= up.z > .13f;
        if (z < -6.4f && z > -7.3f) downhill |= up.z < -.08f;
        if (pose.legs[0].planted && pose.legs[1].planted && std::abs(z) < .35f)
            split |= std::abs(pose.legs[0].foot.sole.y - pose.legs[1].foot.sole.y) > .16f;
        for (int i : {0, 1}) {
            const auto& leg = pose.legs[i];
            const auto& last = before.legs[i];
            if (leg.planted && last.planted)
                require(leg.foot.sole == last.foot.sole && leg.foot.normal == last.foot.normal,
                        "Foot slipped or rolled during support");
            require(glm::distance(leg.foot.sole, last.foot.sole) < 10.f * dt, "Curb caused a jump in the swing");
            const playerRig::Side side(i);
            for (float end : {-.07f,.20f}) for (float edge : {-.05f,.05f}) {
                const auto p = joint(skin, side.foot, {side.ankle.x + edge, 0, side.ankle.z + end});
                const auto hit = world.walkingGroundAt(p.x, p.z, -.01f, 2.f);
                require(hit && p.y + .003f >= hit->height, "Skinned sole penetrated uneven ground");
            }
        }
    }
    require(banked && uphill && downhill && split && player.feet().z < -10,
            "Terrain lane missed the cross slope, grades or split stance");
}

void carry(const PlayerGaits& clips, const CollisionWorld& world, int rate) {
    FPSController player;
    require(player.spawn(locomotion::carrySpawn, world), "Carry spawn failed");
    PlayerLocomotion motion(clips);
    motion.reset(player.movementState(), world);
    constexpr vec3 base{0, .89f, -.025f};
    const float dt = 1.f / rate;
    std::array<vec3, 2> palms{};
    bool bent = false, rotated = false;
    for (int tick = 0; tick < rate * 12; ++tick) {
        const float time = tick * dt;
        player.update(dt, locomotion::carryReplay(time), world);
        motion.update(dt, player.movementState(), world);
        const auto& pose = motion.pose();
        PlayerUpperBody body;
        const auto parcel = locomotion::carryTargets(time, player.feet(), body);
        if (time > 4 && time < 6) {
            const auto& match = motion.diagnostics();
            require(match.frame >= 0 && match.selected.velocity.y > 0 && motion.cycles().mirror,
                    "Inspector missed a mirrored sideways stride");
        }
        const auto skin = playerSkinMatrices(pose, body);
        PlayerUpperBody free;
        free.pitch = body.pitch;
        const auto rest = playerSkinMatrices(pose, free);
        const auto shift = joint(skin, playerRig::pelvis, base) - pose.pelvis;
        require(glm::length(shift) < .175f && glm::distance(vec3(skin[playerRig::head][2]),
                vec3(rest[playerRig::head][2])) < .001f, "Reach exceeded balance limits or moved the gaze");
        if (time > 10.5f) require(skin == rest, "Released hands kept a body offset");
        for (int i : {0, 1}) {
            const playerRig::Side side(i);
            const auto& goal = body.targets[i];
            const auto palm = joint(skin, side.hand, side.palm);
            if (tick) require(glm::distance(palm, palms[i]) < 3.f * dt, "Palm snapped during pickup or release");
            palms[i] = palm;
            if (goal.weight == 1) {
                const auto normal = glm::mat3(skin[side.hand]) * side.palmFrame()[2];
                require(glm::distance(palm, goal.palm) < .002f &&
                        glm::dot(normal, *goal.orientation * vec3(0,0,1)) > .999f, "Lost a parcel grip");
                rotated |= pose.speed > .8f && std::abs(parcel.rotation.y) > .16f;
            }
            const auto& leg = pose.legs[i];
            const auto hip = joint(skin, side.thigh, side.hip);
            const auto knee = joint(skin, side.shin, side.knee);
            const auto ankle = joint(skin, side.foot, side.ankle);
            require(skin[side.foot] == rest[side.foot] && glm::distance(hip, leg.hip + shift) < .001f &&
                    glm::distance(joint(skin, side.thigh, side.knee), knee) < .001f &&
                    std::abs(glm::distance(hip, knee) - glm::distance(leg.hip, leg.knee)) < .001f &&
                    std::abs(glm::distance(knee, ankle) - glm::distance(leg.knee, leg.ankle)) < .001f,
                    "Carry moved an ankle or stretched the legs");
            bent |= shift.y < -.12f && glm::distance(knee, leg.knee) > .08f &&
                    glm::distance(joint(skin, side.collar, side.shoulder),
                                  joint(rest, side.collar, side.shoulder)) > .2f;
        }
    }
    require(motion.diagnostics().frame == -1, "Idle retained a stale motion search");
    require(bent && rotated && player.feet().x > -21.7f, "Did not bend, lift and carry to the far table");
}

void runningReach(const PlayerGaits& clips, const CollisionWorld& world, int rate) {
    // At sprint speed the feet alternate between single and zero support.
    // A continuous low grip must not switch to arms-only on each flight.
    FPSController player;
    require(player.spawn({-29,1.7f,9}, world), "Running carry spawn failed");
    PlayerLocomotion motion(clips);
    motion.reset(player.movementState(), world);
    FPSInput input;
    input.run = true;
    input.forward = 1;
    const float dt = 1.f / rate;
    bool flight = false;
    for (int tick = 0; tick < rate * 2; ++tick) {
        player.update(dt, input, world);
        motion.update(dt, player.movementState(), world);
        const auto& pose = motion.pose();
        flight |= !pose.legs[0].planted && !pose.legs[1].planted && !pose.airborne;
        PlayerUpperBody body;
        locomotion::carryTargets(1.7f, player.feet(), body);
        const auto skin = playerSkinMatrices(pose, body);
        for (int i : {0, 1}) {
            const playerRig::Side side(i);
            require(glm::distance(joint(skin, side.hand, side.palm), body.targets[i].palm) < .002f,
                    "Carried load jumped away from the hands between strides");
        }
    }
    require(flight, "Running reach missed the flight phase");
    input.jump = true;
    for (int i = 0; i < rate / 5; ++i) {
        player.update(dt, input, world);
        motion.update(dt, player.movementState(), world);
    }
    require(motion.pose().airborne && motion.pose().reachBalance == 0 && motion.diagnostics().frame == -1,
            "Jump kept a grounded reach or motion search");
}
} // namespace

int main() try {
    const PlayerGaits clips(VIEWER_PLAYER_GAITS);
    const CollisionWorld world(locomotion::course());
    curbEdges(world);
    for (int rate : {30, 60, 120}) {
        limping(clips, world, rate, 1.15f);
        limping(clips, world, rate, FPSConfig{}.walkSpeed * .75f);
        terrain(clips, world, rate);
        terrain(clips, world, rate, true);
        carry(clips, world, rate);
        runningReach(clips, world, rate);
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
