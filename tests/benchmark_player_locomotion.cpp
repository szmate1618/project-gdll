#include "collision_world.hpp"
#include "course.hpp"
#include "player_locomotion.hpp"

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
    FPSController controller;
    if (!controller.spawn(replay.spawn, world)) throw std::runtime_error("Replay spawn failed");
    std::vector<FPSState> frames;
    frames.push_back(controller.movementState());
    for (int i = 0; i < ticks; ++i) {
        controller.update(dt, replay.input(float(i) / rate), world);
        frames.push_back(controller.movementState());
    }

    // Alternate modes on exactly the same samples. Time eight animation
    // updates together, excluding simulation, skinning and diagnostics.
    constexpr int rounds = 9;
    std::array<std::array<double, rounds>, 2> timings{};
    for (int round = -1; round < rounds; ++round) {
        for (int order = 0; order < 2; ++order) {
            const int mode = (round + 1 + order) % 2;
            const auto selection = mode ? Selection::matched : Selection::blended;
            std::vector<PlayerLocomotion> players(8, PlayerLocomotion(clips, selection));
            for (auto& player : players) player.reset(frames.front(), world);
            const auto start = std::chrono::steady_clock::now();
            for (int i = 1; i <= ticks; ++i)
                for (auto& player : players) player.update(dt, frames[i], world);
            const auto duration = std::chrono::steady_clock::now() - start;
            if (round >= 0) timings[mode][round] = std::chrono::duration<double, std::micro>(duration).count() / ticks;
        }
    }
    for (int mode = 0; mode < 2; ++mode) {
        auto& samples = timings[mode];
        std::sort(samples.begin(), samples.end());
        PlayerLocomotion player(clips, mode ? Selection::matched : Selection::blended);
        player.reset(frames.front(), world);
        float drift = 0;
        int firstMotion = 0, firstContact = 0;
        for (int i = 1; i <= ticks; ++i) {
            const auto previous = player.pose();
            player.update(dt, frames[i], world);
            const auto& pose = player.pose();
            if (!firstMotion && pose.speed > 0) firstMotion = i;
            for (int foot = 0; foot < 2; ++foot) {
                const auto& a = previous.legs[foot];
                const auto& b = pose.legs[foot];
                if (!firstContact && !a.planted && b.planted) firstContact = i;
                if (a.planted && b.planted)
                    drift = std::max(drift, glm::distance(a.foot.sole, b.foot.sole));
            }
        }
        std::cout << replay.name << ',' << (mode ? "matched" : "blended") << ',' << samples[rounds / 2]
                  << ',' << 1000.f * drift << ',' << (firstContact - firstMotion) * dt * 1000.f << '\n';
    }
}
} // namespace

int main() {
    const viewer::CollisionWorld world(locomotion::course());
    const viewer::PlayerGaits clips(VIEWER_PLAYER_GAITS);
    std::cout << "replay,selection,median_us_per_tick_8_players,max_planted_drift_mm,first_contact_ms\n";
    compare({"stops", locomotion::stopSpawn, locomotion::stopReplay}, clips, world);
    compare({"directions", {0, 1.7f, 12}, locomotion::directionReplay}, clips, world);
    compare({"curves", locomotion::curveSpawn, locomotion::curveReplay}, clips, world);
    compare({"transitions", locomotion::transitionSpawn, locomotion::transitionReplay}, clips, world);
}
