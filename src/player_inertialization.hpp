#pragma once

#include <array>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
struct PlayerGaitPose;

// Per-player history in the facing frame. Only upright body motion passes
// through this layer. Contacts and the controller continue on their own clocks.
class PlayerInertialization {
public:
    void apply(PlayerGaitPose& gait, float dt, bool changing);
    void reset() { lastDt_ = window_ = 0; haveVelocity_ = false; }

private:
    struct Step {
        float dt, velocityInterval;
        bool changing;
    };
    struct Response {
        float acceleration, speed, duration;
    };
    template<class Pose, class Vector>
    struct Channel {
        Pose target{}, shown{};
        Vector incoming{}, outgoing{}, offset{}, slope{};
        float remaining = 0;
        Pose advance(Pose next, Step step, Response response);
    };
    using Rotation = Channel<glm::quat, glm::vec3>;
    Channel<glm::vec2, glm::vec2> sway_;
    Rotation hips_, chest_, head_;
    std::array<Rotation, 2> arms_, forearms_;
    float lastDt_ = 0, window_ = 0;
    bool haveVelocity_ = false;
};
} // namespace viewer
