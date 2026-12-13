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

    p.movement.posture = .01f;
    players[2].movement.stance = viewer::PlayerStance::Prone;
    players[3].melee.enabled = true;
    players[4].health = 0;
    players.pop_back();
    sample(.02);
    for (const auto id : {2, 3, 4, 5, 8}) require(!playback.palette(id), "Unsupported or absent player kept a rig");
    require(playback.palette(6) && playback.palette(7), "Other players lost their rigs");
    playback.clear();
    require(!playback.palette(6) && !playback.palette(7), "Reconnect retained actors");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
