#pragma once

#include <cstddef>

namespace viewer {
struct ZombieInstance;
struct ZombiePlayer;
class CollisionWorld;

enum class ZombieSight { none, partial, full };
enum class ZombieSightCone { normal, swipeContact };

struct ZombieObservation {
    ZombieSight sight = ZombieSight::none;
    unsigned clear = 0;
    bool reliable(float squaredDistance) const;
};

// One score for the selected player. Sample times are SimulationClock seconds.
struct ZombieAwareness {
    double level = 0;
    double lastCheck = -1;
    ZombieSight previous = ZombieSight::none;

    void observe(ZombieObservation view, float squaredDistance, double now, bool pursuing);
    // Fixed steps accumulate floating point error at exact threshold times.
    bool alert() const { return level >= 20 - 1e-6; }
    bool investigating() const { return level >= 50 - 1e-6; }
    bool recognized() const { return level >= 100 - 1e-6; }
};

// Polled synchronously from the simulation step. No timers, tasks, or threads.
struct ZombiePerceptionClock {
    bool initialized = false;
    double nextSeconds = 0, period = 0;
    bool due(double now, double squaredDistance, std::size_t zombie);
    // Same stable-ID phase and missed-slot handling, with a fixed period in
    // seconds (e.g. nearby attack eligibility remains 10 Hz at every distance).
    bool dueEvery(double now, double nextPeriod, std::size_t zombie);
};

double zombiePerceptionPeriod(double squaredDistance);
// Scheduled visual evidence. Range and cover apply before suspicion changes.
ZombieObservation observeZombiePlayer(const ZombieInstance& instance, const ZombiePlayer& player,
                                       const CollisionWorld& world, float squaredDistance,
                                       bool pursuing, std::size_t& rayCount);
// Controller-only visibility, also used for attack eligibility. With
// anyClearEnough a single clear ray can terminate the check. Only a confirmed
// hand contact uses the forward half-plane instead of the normal sight cone.
ZombieSight sampleZombieSight(const ZombieInstance& instance, const ZombiePlayer& player,
                             const CollisionWorld& world, std::size_t& rayCount,
                             bool anyClearEnough = false, ZombieSightCone cone = ZombieSightCone::normal);
} // namespace viewer
