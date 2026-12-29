#pragma once

#include "protocol.hpp"
#include "player_injury_arms.hpp"
#include <memory>

namespace viewer { class PhysicsWorld; class CollisionWorld; }

namespace multiplayer {
// The local player alone gets a short collision-free preview. All visible
// corrections and recovery use the server's solved arms. No game contacts
// or hit events are predicted.
class PunchPrediction {
public:
    void reconcile(const PlayerState& state, std::uint64_t tick, double now);
    void advance(const Command& input, double now, glm::vec3 eye, const viewer::CollisionWorld& scene);
    viewer::PlayerBodyPose sample(double now, glm::vec3 eye) const;
private:
    viewer::PlayerBodyPose relativePose(double now) const;
    std::shared_ptr<viewer::PhysicsWorld> sandbox_;
    std::vector<viewer::PlayerBodyPose> preview_;
    viewer::PlayerBodyPose previous_{}, confirmed_{};
    glm::vec3 lastEye_{};
    std::uint64_t sequence_ = 0, lastTick_ = 0, resolved_ = 0;
    double start_ = 0, received_ = 0, readyAt_ = 0;
    float blendSeconds_ = 0;
    viewer::PlayerExertion exertion_;
    float punchSpeed_ = 1;
    viewer::PlayerInjuryArms injuries_;
    bool left_ = false, right_ = false, rightHand_ = true;
    viewer::PunchDrag drag_;
};
} // namespace multiplayer
