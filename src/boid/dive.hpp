#pragma once

#include "simulation.hpp"
#include <algorithm>

namespace viewer::boid {
// All times are 60 Hz simulation ticks. The low, level section is the only
// dangerous part of the flight. Its height never tracks a ducking player.
constexpr int warningTicks = 90, firstCrossing = 90, spacingTicks = 6;
constexpr int maxDivers = 6, maxContacts = 5, levelTicks = 9;
constexpr int diveTicks = firstCrossing + (maxDivers - 1) * spacingTicks + 72;
constexpr int laneHeight = 1150; // mm above the player's feet at commitment

// Rotating a contiguous range in the (unordered) flock gives unique birds
// without sorting, allocating or sending a list of IDs.
struct Divers {
    std::uint32_t first, count, population;
    Divers(std::uint32_t seed, const Flock& flock) {
        const auto key = hash(seed ^ hash(flock.firstBird) ^ hash(flock.control.pass));
        population = flock.birdCount;
        count = std::min(population, 4u + key % 3);
        first = hash(key) % population;
    }
    std::uint32_t index(std::uint32_t lane) const { return (first + lane) % population; }
    std::uint32_t lane(std::uint32_t index) const { return index >= first ? index - first : population - first + index; }
    int lastCrossing() const { return firstCrossing + (static_cast<int>(count) - 1) * spacingTicks; }
};

inline std::uint64_t passId(const Flock& flock) {
    return (std::uint64_t(flock.control.pass) << 32) | flock.firstBird;
}
inline int crossingTick(int lane) { return firstCrossing + lane * spacingTicks; }
inline int elapsedDiveTicks(const Control& control) { return diveTicks - static_cast<int>(control.remainingTicks); }
inline Vec3 laneOffset(Vec3 forward, int lane) {
    // Alternate high and low approaches. A standing capsule intersects each
    // line, crouching lets the high ones pass and a prone box clears all six.
    constexpr int lateral[] = {-80, 260, -320, 100, -230, 310};
    constexpr int height[] = {200, -210, 240, -100, 160, -240};
    return ratio({-forward.z,0,forward.x},lateral[lane],1000) + Vec3{0,height[lane],0};
}

void flyDive(Bird& bird, const Control& control, int lane);
} // namespace viewer::boid
