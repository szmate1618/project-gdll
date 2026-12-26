#pragma once

#include <algorithm>
#include <glm/common.hpp>

namespace viewer {
// The live step planner and the in-place reference cycles use the same
// contact durations. Times are seconds, lengths are metres.
struct PlayerStride {
    static constexpr float halfStance = .115f;
    float interval, contact, widen, shuffle;
    PlayerStride(float speed, float lateralSpeed, float crouch) {
        shuffle = glm::smoothstep(.1f, .9f, lateralSpeed / std::max(.1f, speed));
        const float cadence = glm::smoothstep(0.f, 5.f, speed);
        interval = glm::mix(glm::mix(.42f, .22f, cadence), glm::mix(.28f, .165f, cadence), shuffle)
                   * (1.f - .24f * crouch);
        contact = std::min({1.12f * interval, .66f / std::max(.1f, speed), .30f / std::max(.1f, lateralSpeed)});
        widen = .4f * lateralSpeed * contact;
    }
};

} // namespace viewer
