#pragma once

#include "player_body_pose.hpp"

namespace multiplayer {
// Two intermediate solves between consecutive 20 Hz snapshots. Centres are
// relative to the eye so ordinary root corrections can still be applied.
struct PunchSamples {
    struct Arm { glm::vec3 forearm{}, fist{}; };
    using Frame = std::array<Arm, 2>;
    std::array<Frame, 2> between{};
    std::uint8_t hands = 0;
};
} // namespace multiplayer
