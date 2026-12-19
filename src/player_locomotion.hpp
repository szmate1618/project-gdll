#pragma once

#include "player_gaits.hpp"
#include "player_ground.hpp"
#include "player_inertialization.hpp"

#include <array>
#include <glm/glm.hpp>
#include <optional>

namespace viewer {
class CollisionWorld;
struct Contact;
struct FPSState;
struct PlayerVault;

struct PlayerLegPose {
    glm::vec3 hip{}, knee{}, ankle{};
    PlayerFootPose foot, landing;
    bool planted = false;
};

struct PlayerArmSupport {
    glm::vec3 wrist{}, normal{0, 1, 0};
    float weight = 1; // Zero on the free side of a one-handed vault.
};

struct PlayerLocomotionPose {
    glm::vec3 pelvis{};
    float pelvisYaw = 0, torsoYaw = 0, speed = 0, stridePhase = 0;
    float posture = 0; // Continuous controller posture, including obstructed transitions.
    bool airborne = false; // Jump or fall, distinct from the flight phase of a run.
    PlayerGaitPose gait;
    std::array<PlayerLegPose, 2> legs; // Left, right.
    std::array<PlayerArmSupport, 2> supports; // World-space crawl or vault contacts.
    float vaultSupport = 0; // Common reach and release envelope.
    float reachBalance = 0; // Weight transfer available for on-foot interaction.
};

// One instance per player on foot. Feed successive solved movement samples,
// never input intent. The pose has no authority over the controller or camera.
class PlayerLocomotion {
public:
    // The shared clip library must outlive the player.
    enum class Selection { matched, matchedWithoutInertia, blended };
    explicit PlayerLocomotion(const PlayerGaits& gaits, Selection selection = Selection::matched)
        : gaits_(gaits), selection_(selection) {}
    void reset(const FPSState& player, PlayerGround ground);
    // Returns true for a continuous step. Hand locks use the same reset as feet.
    bool update(float seconds, const FPSState& player, PlayerGround ground);
    const PlayerLocomotionPose& pose() const { return result_; }
    const PlayerTransition& transition() const { return matcher_.transition(); }
    const PlayerMatchDiagnostics& diagnostics() const { return matcher_.diagnostics(); }
    PlayerCycleMix cycles() const { return PlayerCycleMix(gaitSpeed_, direction_); }
    const PlayerTurn& turn() const { return turn_; }
    bool playsTurnClip() const { return turn_.step > 0 && selection_ != Selection::blended; }

private:
    static constexpr float hipHeight = .925f, hipOffset = .095f, ankleHeight = .085f;
    static constexpr float segmentLength = .43f, legReach = 2.f * segmentLength - .002f;
    struct Swing {
        PlayerFootPose from;
        float progress = 0, duration = 0;
        glm::vec3 aim{};
        bool opening = false;
    };
    void placeFeet(float yaw, PlayerGround ground);
    void flight(float dt, glm::vec3 travel, const FPSState& player, const CollisionWorld& world);
    void balance(float dt, const FPSState& player, bool stairs);
    void solveLegs(float yaw, float dt, const FPSState& player, PlayerGround ground);
    void crouch(float weight);
    void swim(float dt);
    float swimPhase_ = 0, swimDrive_ = 0;
    void vault(const PlayerVault& path);
    void climb(const PlayerVault& path, glm::vec3 forward, glm::vec3 right);
    void crawl(float dt, const FPSState& player, const CollisionWorld& world, float prone);
    void updateStance(float dt, glm::vec3 velocity, float facing, bool bothDown);
    std::optional<float> updateBraking(float dt, glm::vec3 velocity, float acceleration);
    void advanceFeet(float dt, glm::vec3 velocity, float facing, PlayerGround ground);
    void limitWallStride(const Contact& face, float yaw);
    void separateSwings(PlayerGround ground);
    void sampleGait(float dt, float interval, glm::vec3 velocity);
    void weightTransfer(PlayerGaitPose& gait, float dt) const;
    const PlayerGaits& gaits_;
    Selection selection_;
    PlayerMotionMatcher matcher_;
    PlayerInertialization inertia_;
    PlayerTurn turn_;
    // Keep the live step targets separate from the lowered pose. A crawl
    // ankle must never become the starting point of the next upright step.
    PlayerLocomotionPose pose_, result_;
    std::array<Swing, 2> swings_{};
    glm::vec3 root_{}, previousVelocity_{};
    glm::vec3 approachVelocity_{}; // Smoothed world-space travel before a reversal.
    float pivotAge_ = -1;
    bool pivotRight_ = false;
    glm::vec2 grade_{}; // Filtered rise per metre forward and left of the pelvis.
    glm::vec2 legInjury_{}; // Smoothed left/right weights, never applied to root travel.
    glm::vec2 direction_{1, 0}, lean_{}; // Facing-relative (forward, right).
    float stanceYaw_ = 0, stepWait_ = 0, unsupportedTime_ = 0;
    float gaitSpeed_ = 0;
    float brakeWeight_ = 0;
    bool firstStep_ = true;
    float crawlPhase_ = 0, crawlWeight_ = 0, lastYaw_ = 0;
    float landingAge_ = 0, landingStrength_ = 0;
    double elapsed_ = 0;
    int nextFoot_ = 1;
    bool initialized_ = false, turning_ = false;
};
} // namespace viewer
