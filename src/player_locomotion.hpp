#pragma once

#include "player_gaits.hpp"

#include <array>
#include <glm/glm.hpp>

namespace viewer {
class CollisionWorld;
struct FPSState;

// World-space metres, Y up. The sole is the contact point below the ankle.
struct PlayerFootPose {
    glm::vec3 sole{}, normal{0, 1, 0};
    float yawDegrees = 0;
};

struct PlayerLegPose {
    glm::vec3 hip{}, knee{}, ankle{};
    PlayerFootPose foot, landing;
    bool planted = false;
};

struct PlayerLocomotionPose {
    glm::vec3 pelvis{};
    float pelvisYaw = 0, torsoYaw = 0, speed = 0, stridePhase = 0;
    bool airborne = false; // Jump or fall, distinct from the flight phase of a run.
    PlayerGaitPose gait;
    std::array<PlayerLegPose, 2> legs; // Left, right.
};

// One instance per standing player. Feed successive solved movement samples,
// never input intent. The pose has no authority over the controller or camera.
class PlayerLocomotion {
public:
    // The shared clip library must outlive the player.
    explicit PlayerLocomotion(const PlayerGaits& gaits) : gaits_(gaits) {}
    void reset(const FPSState& player, const CollisionWorld& world);
    void update(float seconds, const FPSState& player, const CollisionWorld& world);
    const PlayerLocomotionPose& pose() const { return pose_; }

private:
    struct Swing {
        PlayerFootPose from;
        float progress = 0, duration = 0;
        glm::vec3 aim{};
    };
    void placeFeet(float yaw, const CollisionWorld& world);
    void flight(float dt, glm::vec3 travel, const FPSState& player, const CollisionWorld& world);
    void solveLegs(float yaw, float dt);
    void updateStance(float dt, glm::vec3 velocity, float facing, bool bothDown);
    void advanceFeet(float dt, glm::vec3 velocity, float facing, const CollisionWorld& world);
    void separateSwings(const CollisionWorld& world);
    void sampleGait(float dt, float interval);
    const PlayerGaits& gaits_;
    PlayerLocomotionPose pose_;
    std::array<Swing, 2> swings_{};
    glm::vec3 root_{}, previousVelocity_{};
    glm::vec2 direction_{1, 0}, lean_{}; // Facing-relative (forward, right).
    float stanceYaw_ = 0, stepWait_ = 0, unsupportedTime_ = 0;
    float gaitSpeed_ = 0;
    float landingAge_ = 0, landingStrength_ = 0;
    double elapsed_ = 0;
    int nextFoot_ = 1;
    bool initialized_ = false, turning_ = false;
};
} // namespace viewer
