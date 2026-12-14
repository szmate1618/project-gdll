#include "collision_world.hpp"
#include "course.hpp"
#include "player_locomotion.hpp"
#include "player_rig.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace viewer;
using Selection = PlayerLocomotion::Selection;
constexpr int rate = 120, ticks = 12 * rate;
constexpr float dt = 1.f / rate;

struct Replay {
    const char* name;
    glm::vec3 spawn;
    FPSInput (*input)(float);
};

void compare(Replay replay, const PlayerGaits& clips, const CollisionWorld& world) {
    const PlayerGround ground(world, &locomotion::stairs());
    FPSController controller;
    if (!controller.spawn(replay.spawn, world)) throw std::runtime_error("Replay spawn failed");
    std::vector<FPSState> frames;
    frames.push_back(controller.movementState());
    for (int i = 0; i < ticks; ++i) {
        controller.update(dt, replay.input(float(i) / rate), world);
        frames.push_back(controller.movementState());
    }

    // Rotate modes on exactly the same samples. Time eight animation
    // updates together, excluding simulation, skinning and diagnostics.
    constexpr int rounds = 9;
    constexpr std::array modes{Selection::blended, Selection::matchedWithoutInertia, Selection::matched};
    constexpr std::array names{"blended", "matched_no_inertia", "matched"};
    std::array<std::array<double, rounds>, modes.size()> timings{};
    for (int round = -1; round < rounds; ++round) {
        for (std::size_t order = 0; order < modes.size(); ++order) {
            const auto mode = (round + 1 + order) % modes.size();
            std::vector<PlayerLocomotion> players(8, PlayerLocomotion(clips, modes[mode]));
            for (auto& player : players) player.reset(frames.front(), ground);
            const auto start = std::chrono::steady_clock::now();
            for (int i = 1; i <= ticks; ++i)
                for (auto& player : players) player.update(dt, frames[i], ground);
            const auto duration = std::chrono::steady_clock::now() - start;
            if (round >= 0) timings[mode][round] = std::chrono::duration<double, std::micro>(duration).count() / ticks;
        }
    }
    for (std::size_t mode = 0; mode < modes.size(); ++mode) {
        auto& samples = timings[mode];
        std::sort(samples.begin(), samples.end());
        PlayerLocomotion player(clips, modes[mode]);
        player.reset(frames.front(), ground);
        float drift = 0, peakAcceleration = 0;
        glm::vec3 wrists[2]{}, velocity[2]{};
        int firstMotion = 0, firstContact = 0;
        for (int i = 1; i <= ticks; ++i) {
            const auto previous = player.pose();
            player.update(dt, frames[i], ground);
            const auto& pose = player.pose();
            const auto skin = playerSkinMatrices(pose);
            if (!firstMotion && (pose.speed > 0 || player.turn().step)) firstMotion = i;
            for (int sideIndex = 0; sideIndex < 2; ++sideIndex) {
                const auto& a = previous.legs[sideIndex];
                const auto& b = pose.legs[sideIndex];
                if (!firstContact && !a.planted && b.planted) firstContact = i;
                if (a.planted && b.planted)
                    drift = std::max(drift, glm::distance(a.foot.sole, b.foot.sole));
                const playerRig::Side side(sideIndex);
                const auto wrist = glm::vec3(skin[side.hand] * glm::vec4(side.wrist, 1)) - frames[i].feet;
                const auto v = (wrist - wrists[sideIndex]) / dt;
                if (i > 2) peakAcceleration = std::max(peakAcceleration, glm::distance(v, velocity[sideIndex]) / dt);
                velocity[sideIndex] = v;
                wrists[sideIndex] = wrist;
            }
        }
        std::cout << replay.name << ',' << names[mode] << ',' << samples[rounds / 2]
                  << ',' << 1000.f * drift << ',' << (firstContact - firstMotion) * dt * 1000.f
                  << ',' << peakAcceleration << '\n';
    }
}
} // namespace

int main() {
    const viewer::CollisionWorld world(locomotion::course());
    const viewer::PlayerGaits clips(VIEWER_PLAYER_GAITS);
    std::cout << "replay,selection,median_us_per_tick_8_players,max_planted_drift_mm,first_contact_ms,"
                 "peak_root_relative_wrist_acceleration_m_s2\n";
    compare({"stops", locomotion::stopSpawn, locomotion::stopReplay}, clips, world);
    compare({"turns", {0, 1.7f, 12}, locomotion::turnReplay}, clips, world);
    compare({"stairs", locomotion::stairSpawn, locomotion::stairReplay}, clips, world);
    compare({"terrain", locomotion::terrainSpawn, locomotion::terrainReplay}, clips, world);
    compare({"ledge", locomotion::ledgeSpawn, locomotion::ledgeReplay}, clips, world);
    compare({"diagonals", locomotion::diagonalSpawn, locomotion::diagonalReplay}, clips, world);
    compare({"directions", {0, 1.7f, 12}, locomotion::directionReplay}, clips, world);
    compare({"curves", locomotion::curveSpawn, locomotion::curveReplay}, clips, world);
    compare({"transitions", locomotion::transitionSpawn, locomotion::transitionReplay}, clips, world);
    compare({"interruptions", locomotion::interruptionSpawn, locomotion::interruptionReplay}, clips, world);
}
