#pragma once

#include "protocol.hpp"

#include <deque>
#include <vector>

namespace multiplayer {
// Player-only presentation on the 60 Hz server timeline. Borrow the existing
// snapshot buffer for one sample, never the controller's predicted state.
class PlayerPlayback {
public:
    void sample(const std::deque<Snapshot>& history, double targetTick, double now);
    const std::vector<PlayerState>& players() const { return players_; }
    double seconds() const { return tick_ / 60.; }
    double keepFrom() const; // Oldest tick still needed for a grounded correction.

private:
    void advance(double target, double latest, double now);
    std::vector<PlayerState> players_;
    double tick_ = 0, lastTime_ = 0, lateEndpoint_ = -1;
    bool initialized_ = false, started_ = false;
};
} // namespace multiplayer
