#include "client/remote_locomotion.hpp"
#include "collision_world.hpp"
#include "interior_fixture.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
glm::vec3 point(const viewer::PlayerPalette& pose, int bone, glm::vec3 p) {
    return glm::vec3(pose[bone] * glm::vec4(p, 1));
}
} // namespace

int main() try {
    using namespace multiplayer;
    viewer::Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-30,0,-30}, {-30,0,30}, {30,0,30}, {30,0,-30}, "terrain");
    interior_fixture::bounds(model);
    const viewer::CollisionWorld world(model);
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(maxPlayers);
    for (std::size_t i = 0; i < players.size(); ++i) {
        auto& p = players[i];
        p.id = static_cast<std::uint32_t>(i + 1);
        p.movement.feet = {float(i) * 2.f, .002f, 0};
        p.movement.grounded = true;
    }
    const auto sample = [&](double t) { playback.update(players, 1, t, world); };
    sample(1);
    require(!playback.palette(1), "First-person player received a remote body");
    const viewer::playerRig::Side left(0);
    const auto sole = [&](std::uint32_t id) {
        return point(*playback.palette(id), left.foot, {left.ankle.x, 0, left.ankle.z});
    };
    const auto fixed = sole(2);
    float lift = 0;
    for (int frame = 1; frame <= 60; ++frame) {
        for (auto& p : players) if (p.id > 2) p.movement.feet.z -= .01f * p.id;
        std::reverse(players.begin(), players.end());
        sample(1 + frame / 60.);
        lift = std::max(lift, sole(7).y);
        require(glm::distance(sole(2), fixed) < .0001f, "Reordered remote players shared foot locks");
        const auto old = *playback.palette(7);
        sample(1 + frame / 60.);
        require(*playback.palette(7) == old, "Stalled snapshot clock advanced a pose");
    }
    require(lift > .03f && sole(7).z < -3.4f, "Walking player never stepped away from spawn");
    auto& p = players[1];
    const auto rest = *playback.palette(2);
    p.movement.lean = 1;
    p.pitch = 30;
    sample(2.01);
    const auto head = [](const auto& m) { return point(m, viewer::playerRig::head, {0, 1.7f, .06f}); };
    require(glm::distance(sole(2), fixed) < .0001f && glm::distance(head(rest), head(*playback.palette(2))) > .2f,
            "Leaning should move the head and keep feet still");

    p.vehicle = 0;
    sample(2.02);
    require(!playback.palette(2), "Seated player kept walking");
    p.vehicle = noVehicle;
    p.movement.lean = p.pitch = 0;
    p.movement.feet.x += .3f;
    sample(2.03);
    require(std::abs(sole(2).x - fixed.x - .3f) < .001f, "Vehicle exit retained locks");
    p.movement.feet.z = 19;
    sample(2.04);
    require(std::abs(sole(2).z - 19) < .1f, "Teleport retained locks");
    p.movement.feet.z = 0;
    sample(.01);
    require(std::abs(sole(2).z) < .1f, "Clock reset retained locks");

    const auto standing = *playback.palette(2);
    const auto planted = sole(2);
    p.movement.posture = .01f;
    players[2].movement.stance = viewer::PlayerStance::Prone;
    players[2].movement.posture = 2;
    players[3].movement.posture = 1;
    players[3].movement.stance = viewer::PlayerStance::Crouched;
    players[4].health = 0;
    players.pop_back();
    sample(.02);
    for (const auto id : {5, 8}) require(!playback.palette(id), "Dead or absent player kept a rig");
    require(playback.palette(2) && playback.palette(3) && playback.palette(4), "Stance change dropped the rig");
    require(glm::distance(head(standing), head(*playback.palette(2))) < .025f &&
            head(*playback.palette(3)).y < .45f && head(*playback.palette(4)).y < 1.1f,
            "Remote rig ignored continuous posture");
    p.movement.stance = viewer::PlayerStance::Prone;
    p.movement.posture = 1.36f;
    sample(.04);
    const auto partial = head(*playback.palette(2));
    sample(.06);
    require(partial.y > .55f && partial.y < .85f && glm::distance(partial, head(*playback.palette(2))) < .015f,
            "Partially blocked stance completed on the playback clock");

    p.movement.posture = 0;
    p.movement.stance = viewer::PlayerStance::Standing;
    p.yaw = -40;
    p.pitch = 25;
    sample(.08);
    const auto& look = *playback.palette(2);
    const auto chest = glm::vec3(look[viewer::playerRig::chest][2]);
    const auto face = glm::vec3(look[viewer::playerRig::head][2]);
    require(face.x > .5f && face.y > .2f && chest.x > .08f && chest.x < face.x &&
            glm::distance(sole(2), planted) < .001f, "View turn did not lead chest independently of feet");

    p.yaw = -90;
    p.pitch = 0;
    const auto palm = [&](const viewer::playerRig::Side& side) {
        return point(*playback.palette(2), side.hand, side.palm);
    };
    const viewer::playerRig::Side right(1);
    p.holdingProp = true;
    for (int j = 1; j <= 14; ++j) sample(.08 + .02 * j);
    require(palm(left).z < -.32f && palm(right).z < -.32f, "Prop reach did not raise both hands");
    p.holdingProp = false;
    p.handInventoryActive = true;
    sample(.38);
    require(palm(right).z < -.32f, "Inventory grip dropped the hand pose");
    p.handInventoryActive = false;
    p.melee.enabled = true;
    const auto hand = [&](int i, float distance) {
        const auto fist = static_cast<std::size_t>(i ? viewer::PlayerBodyPart::rightFist : viewer::PlayerBodyPart::leftFist);
        const auto target = p.movement.feet + glm::vec3(i ? .21f : -.21f, 1.45f, -distance);
        auto& parts = p.melee.parts;
        parts[fist] = parts[fist - 1] = glm::mat4(1);
        parts[fist][3] = {target, 1};
        parts[fist - 1][3] = {target + glm::vec3(0, -.10f, .09f), 1};
        return target;
    };
    const auto goal = hand(0, .48f);
    const auto other = hand(1, .24f);
    for (int j = 1; j <= 12; ++j) sample(.38 + .02 * j);
    require(playback.palette(2) && glm::distance(palm(left), goal) < .001f &&
            glm::distance(palm(right), other) < .001f && glm::distance(sole(2), planted) < .001f,
            "Physical hand targets detached or reset the lower body");
    hand(0, 1.45f);
    sample(.64);
    const auto& stretched = *playback.palette(2);
    const auto shoulder = point(stretched, left.arm, left.shoulder);
    const auto elbow = point(stretched, left.arm, left.elbow);
    const auto wrist = point(stretched, left.hand, left.wrist);
    require(glm::distance(shoulder, wrist) < .57f && glm::distance(shoulder, wrist) > .54f &&
            glm::distance(elbow, point(stretched, left.forearm, left.elbow)) < .001f,
            "Out-of-reach hand stretched or disconnected a limb");
    p.melee.enabled = false;
    sample(.65);
    require(glm::distance(palm(left), wrist) < .18f, "Hand snapped out of a physical pose");
    for (int j = 1; j <= 10; ++j) sample(.65 + .02 * j);
    require(palm(left).y < 1.1f && glm::distance(sole(2), planted) < .001f, "Pose release displaced feet or stuck");
    p.movement.posture = 2;
    p.melee.enabled = true;
    const auto elevated = p.movement.feet + glm::vec3(-.2f, .29f, -.23f);
    auto& parts = p.melee.parts;
    parts[static_cast<std::size_t>(viewer::PlayerBodyPart::leftFist)][3] = {elevated, 1};
    parts[static_cast<std::size_t>(viewer::PlayerBodyPart::leftLowerArm)][3] =
        {elevated + glm::vec3(-.02f, -.05f, .1f), 1};
    sample(1.05);
    require(palm(left).y < .1f && palm(right).y < .1f, "Prone guard overrode the arm supports");
    p.melee.striking = 1;
    sample(1.11);
    require(glm::distance(palm(left), elevated) < .002f && palm(right).y < .1f,
            "Active hand displaced the opposite supporting arm");
    p.melee = {};
    p.movement.feet.x += 8.f;
    sample(1.12);
    require(palm(left).y < .1f && std::abs(palm(left).x - p.movement.feet.x) < .4f,
            "Teleport retained an upper body target");
    require(playback.palette(6) && playback.palette(7), "Other players lost their rigs");
    playback.clear();
    require(!playback.palette(6) && !playback.palette(7), "Reconnect retained actors");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
