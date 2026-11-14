#pragma once
#include "melee_sweep.hpp"
#include <set>
#include <vector>

namespace viewer {
class ZombieMeleeQuery;
class DogMeleeQuery;

// Capture the stationary weapon at the start of the damaging cut, before any
// contact mutates an actor. Exclusions last until the next swing, even after
// separation or camera movement. World shapes remain in their original frame.
class MeleeInitialOverlaps {
public:
    bool captured() const { return captured_; }
    void capture(std::vector<MeleeSweep> shapes, const ZombieMeleeQuery& zombies, DogMeleeQuery& dogs);
    bool ignoresZombie(std::size_t id) const { return zombies_.count(id) != 0; }
    bool ignoresSolid(const MeleeCollider& solid) const;
    void excludeDogs(DogMeleeQuery& query) const;
private:
    bool captured_ = false;
    std::vector<MeleeSweep> shapes_;
    std::set<std::size_t> zombies_, dogs_;
};
} // namespace viewer
