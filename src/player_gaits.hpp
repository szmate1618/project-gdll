#pragma once

#include "player_motion_matching.hpp"

#include <array>
#include <filesystem>
#include <vector>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
// Rig space faces +Z, +X is the player's left. Rotations are parent-local.
struct PlayerGaitPose {
    glm::vec2 sway{}; // Lateral and vertical offsets in metres, without root travel.
    glm::quat hips{1, 0, 0, 0}, chest{1, 0, 0, 0}, head{1, 0, 0, 0};
    struct Side {
        glm::quat arm{1, 0, 0, 0}, forearm{1, 0, 0, 0};
        float lift = 0, pitch = 0; // Swing foot clearance (m) and toe-down angle (rad).
    };
    std::array<Side, 2> sides; // Left, right.
    // Radians forward and toward the player's right. Keep the head level.
    void lean(glm::vec2 radians);
};
PlayerGaitPose blendGait(const PlayerGaitPose& a, const PlayerGaitPose& b, float weight);

struct PlayerTurn {
    int degrees = 0; // Signed reference angle. Positive turns lead with the right foot.
    int steps = 0, step = 0; // Number of swings, then number already started.
    float stepTime = 0;
};

// The sampler and the demo inspector share these clip choices and weights.
struct PlayerCycleMix {
    enum Cycle { walk, jog, run, sideStep, shuffle, backStep, backRun, count };
    static constexpr const char* names[] = {"walk", "jog", "run", "sideStep", "shuffle", "backStep", "backRun"};
    struct Pair { Cycle slow, fast; float weight; };
    PlayerCycleMix(float speed, glm::vec2 direction);
    Pair longitudinal, lateral;
    float drive, side;
    bool mirror;
};

// Immutable after loading. All local and remote players can use the same keys.
class PlayerGaits {
public:
    explicit PlayerGaits(const std::filesystem::path& path);
    const PlayerMotionIndex& motionIndex() const { return motions_; }
    // Phase 0 is left touchdown, .5 is right touchdown. Idle uses its own clock.
    // Direction is (forward, right) in the facing frame, filtered during pivots.
    // Crouch uses the controller posture, saturated at 1 before the prone layer.
    PlayerGaitPose sample(float speed, float phase, double elapsed, glm::vec2 direction = {1, 0},
                          float crouch = 0) const;
    bool hasPostures() const { return !crawl_.keys.empty(); }
    PlayerGaitPose prone(float phase, double elapsed, float drive) const;
    PlayerGaitPose airborne(float seconds, bool rising) const;
    PlayerGaitPose landing(float seconds) const;
    // Consecutive facing-relative (forward, right) velocities in m/s.
    void applyTransition(PlayerGaitPose& gait, PlayerTransition& playback, glm::vec2 incoming,
                         glm::vec2 velocity, PlayerStepContacts contacts, float dt) const;
    // Load the supporting leg during a reversal without replacing its ankle
    // tracks. Returns false once the one-shot has finished.
    bool applyPivot(PlayerGaitPose& gait, float seconds, bool rightSupport) const;
    PlayerTurn matchTurn(float degrees, float degreesPerSecond) const;
    void applyTurn(PlayerGaitPose& gait, const PlayerTurn& turn, float swingProgress) const;
private:
    struct Clip {
        std::vector<PlayerGaitPose> keys;
        std::size_t rightStrike = 0;
        float duration = 0;
        PlayerGaitPose cycle(float phase) const;
        PlayerGaitPose once(float seconds) const;
    };
    Clip idle_, pivot_;
    std::array<Clip, PlayerCycleMix::count> cycles_;
    Clip takeoff_, air_, landing_;
    Clip crouchIdle_, crouchWalk_, crouchBack_, crouchSide_, proneIdle_, crawl_;
    struct TurnClip { int degrees; Clip motion; };
    std::array<TurnClip, 3> turns_{{{45, {}}, {90, {}}, {180, {}}}};
    struct TransitionClip {
        Clip motion;
        struct Marker { glm::vec2 velocity; unsigned support; };
        std::vector<Marker> path;
    };
    std::array<TransitionClip, std::size_t(PlayerTransition::Kind::none)> transitions_;
    PlayerTransition selectTransition(glm::vec2 incoming, glm::vec2 velocity,
                                      PlayerStepContacts contacts, float dt) const;
    PlayerMotionIndex motions_;
};
} // namespace viewer
