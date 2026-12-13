#include "collision_world.hpp"
#include "course.hpp"
#include "fps_controller.hpp"
#include "player_locomotion.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Trial {
    const CollisionWorld& world;
    FPSController player, reference;
    PlayerLocomotion motion;
    float dt, drift = 0;
    int lifts[2]{};

    Trial(const CollisionWorld& scene, int rate, float x = 0, float z = 3)
        : world(scene), dt(1.f / rate) {
        require(player.spawn({x, 1.7f, z}, world), "Player spawn failed");
        reference.restoreMovement(player.movementState());
        motion.reset(player.movementState(), world);
    }

    const PlayerLocomotionPose& tick(FPSInput input = {}) {
        player.update(dt, input, world);
        reference.update(dt, input, world);
        const auto before = motion.pose();
        motion.update(dt, player.movementState(), world);
        require(player.feet() == reference.feet(), "Presentation changed the controller path");
        const auto& pose = motion.pose();
        for (int i = 0; i < 2; ++i) {
            const auto& leg = pose.legs[i];
            const auto& old = before.legs[i];
            if (old.planted && !leg.planted) ++lifts[i];
            if (old.planted && leg.planted)
                drift = std::max(drift, glm::distance(leg.foot.sole, old.foot.sole));
            require(drift < .0001f, "Planted foot slid");
            require(std::abs(glm::distance(leg.knee, leg.hip) - .43f) < .001f &&
                    std::abs(glm::distance(leg.knee, leg.ankle) - .43f) < .001f,
                    "Knee solver changed segment length");
        }
        return pose;
    }
};

void turnAndTap(const CollisionWorld& world, int rate) {
    Trial t(world, rate);
    for (int i = 0; i < rate; ++i) t.tick({0, 0, -70});
    require(t.lifts[0] + t.lifts[1] == 0, "A small look should only turn the torso");
    for (int i = 0; i < rate * 2; ++i) {
        const auto& p = t.tick({0, 0, 0});
        require(p.legs[0].planted || p.legs[1].planted, "Both feet lifted during a turn");
    }
    require(t.lifts[0] >= 2 && t.lifts[1] >= 2 && std::abs(t.motion.pose().pelvisYaw) < 1.f,
            "A quarter turn needs alternating short steps");
    Trial tap(world, rate);
    for (int i = 0; i < rate / 10; ++i) tap.tick({1});
    for (int i = 0; i < rate; ++i) tap.tick();
    require(tap.lifts[0] == 1 && tap.lifts[1] == 1, "Tap must step and settle");
    for (const auto& leg : tap.motion.pose().legs)
        require(leg.planted && std::abs(leg.foot.sole.z - tap.player.feet().z) < .026f,
                "Tap left the trailing foot behind");
}

void obstacles(const CollisionWorld& world, int rate) {
    Trial wall(world, rate, 4);
    for (int i = 0; i < rate * 2; ++i) wall.tick({1});
    const int steps = wall.lifts[0] + wall.lifts[1];
    for (int i = 0; i < rate; ++i) wall.tick({1});
    require(wall.player.feet().z > .29f && wall.player.feet().z < .31f &&
            wall.lifts[0] + wall.lifts[1] == steps, "Player kept walking against a wall");

    Trial stairs(world, rate, 0, 1);
    for (float direction : {1.f, -1.f}) {
        bool seen[4]{};
        for (int i = 0; i < rate * 3; ++i) {
            const auto& p = stairs.tick({direction * .32f});
            for (const auto& leg : p.legs) if (leg.planted) {
                const auto& sole = leg.foot.sole;
                const int level = std::clamp(int(std::ceil(-sole.z / .55f)), 0, 3);
                require(std::abs(sole.y - .18f * level) < .002f, "Foot missed a stair surface");
                const auto toe = world.walkingGroundAt(sole.x, sole.z - .19f, -.1f, 1.f);
                require(toe && toe->height <= sole.y + .002f, "Planted toes penetrated a riser");
                seen[level] = true;
            }
        }
        for (bool contact : seen) require(contact, "Skipped a tread at slow speed");
    }
    Trial ramp(world, rate, -4);
    bool tilted = false;
    for (int i = 0; i < rate * 2; ++i)
        for (const auto& leg : ramp.tick({.5f}).legs)
            if (leg.planted && leg.foot.normal.z > .18f) tilted = true;
    require(tilted, "Soles did not follow the ramp");

    Trial descent(world, rate, -4, -3);
    for (int i = 0; i < rate * 2; ++i) {
        const auto before = descent.motion.pose();
        const auto& after = descent.tick({1, 0, -90, true});
        for (int j = 0; j < 2; ++j)
            require(glm::distance(before.legs[j].foot.sole, after.legs[j].foot.sole) < 20.f / rate,
                    "Swing jumped when the landing entered probe range");
    }
}

void runAndJump(const CollisionWorld& world, int rate) {
    Trial t(world, rate, 8, 10);
    bool flight = false;
    for (int i = 0; i < rate * 2; ++i) {
        const auto& p = t.tick({1, 0, -90, true});
        if (!p.legs[0].planted && !p.legs[1].planted) flight = true;
    }
    require(flight && t.motion.pose().speed > 5, "Run lacks a flight phase");
    for (int i = 0; i < rate; ++i) {
        const auto& p = t.tick({0, 0, -90, false, i == 0});
        if (!t.player.grounded()) require(!p.legs[0].planted && !p.legs[1].planted, "Airborne foot lock");
    }
    require(t.player.grounded(), "Player did not land");
}

void independentPlayers(const CollisionWorld& world) {
    std::array<PlayerLocomotion, 8> players;
    FPSState state;
    state.grounded = true;
    for (int frame = 0; frame < 90; ++frame) {
        for (int i = 0; i < 8; ++i) {
            state.feet = {float(i), 0, 9.f - i * frame * .002f};
            players[i].update(1.f / 60, state, world);
        }
    }
    for (int i = 0; i < 8; ++i) {
        const auto& p = players[i].pose();
        require(std::abs(p.pelvis.x - i) < .04f && std::abs(p.speed - i * .12f) < .001f,
                "Shared state across players");
    }
    state.feet = {-10, 0, 8};
    players.back().update(1.f / 60, state, world);
    for (const auto& leg : players.back().pose().legs)
        require(glm::distance(leg.foot.sole, state.feet) < .15f, "Teleport retained stale foot locks");
}
} // namespace

int main() try {
    const viewer::CollisionWorld world(locomotion::course());
    for (const int rate : {30, 120}) {
        turnAndTap(world, rate);
        obstacles(world, rate);
        runAndJump(world, rate);
    }
    independentPlayers(world);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
