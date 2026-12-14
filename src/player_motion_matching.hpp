#pragma once

#include <array>
#include <vector>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
class PlayerGaits;
struct PlayerGaitPose;
struct PlayerLocomotionPose;

// The live step planner and the in-place reference cycles use the same
// contact durations. Times are seconds, lengths are metres.
struct PlayerStride {
    static constexpr float halfStance = .115f;
    float interval, contact, widen, shuffle;
    PlayerStride(float speed, float lateralSpeed, float crouch);
};

// Features use the current facing frame (forward, right, up). Positions
// are relative to the root, velocities include root travel in m/s.
struct PlayerMotionFeatures {
    glm::vec3 hipVelocity{};
    struct Foot {
        glm::vec3 position{}, velocity{};
        bool planted = false;
    };
    std::array<Foot, 2> feet{};
};

struct PlayerMotionQuery {
    PlayerMotionFeatures pose;
    glm::vec2 velocity{};
    float acceleration = 0, turnRate = 0; // m/s² along travel, radians/s to the right.
    float phase = 0;
};

struct PlayerMotionMatch {
    glm::vec2 velocity{};
    float turnRate = 0, phaseOffset = 0;
    bool sameTrack(const PlayerMotionMatch& other) const {
        return velocity == other.velocity && turnRate == other.turnRate;
    }
};

// Exact features of the last winning sample. Each future point stores
// displacement (x,y) and heading (z,w) in the query's forward/right frame.
struct PlayerMatchDiagnostics {
    std::array<glm::vec4, 2> predicted{}, reference{};
    PlayerMotionMatch selected{};
    int frame = -1;
    float pathCost = 0, poseCost = 0, phaseCost = 0, switchCost = 0;
    float total() const { return pathCost + switchCost + poseCost + phaseCost; }
};

// One-shot entry and playback are independent of the looping stride clock.
struct PlayerTransition {
    enum class Kind {
        start, sideStart, stop, sprintStop, sideStop, cut, sprintCut,
        diagonalStart, backDiagonalStart, diagonalStop, diagonalSprintStop, backDiagonalStop,
        backDiagonalSprintStop, diagonalCut, diagonalSprintCut, crossCut, sprintCrossCut, none
    };
    static const char* clipName(Kind kind);
    static bool isStart(Kind kind) {
        return kind == Kind::start || kind == Kind::sideStart ||
               kind == Kind::diagonalStart || kind == Kind::backDiagonalStart;
    }
    Kind kind = Kind::none;
    bool mirrored = false;
    float age = 0, weight = 0;
};

struct PlayerStepContacts {
    unsigned support = 0; // Left = 1, right = 2.
    bool opening = false;
    unsigned supportMask(bool mirrored) const {
        return mirrored ? ((support & 1u) << 1) | ((support & 2u) >> 1) : support;
    }
};

class PlayerMotionIndex {
public:
    PlayerMotionMatch search(const PlayerMotionQuery& query, const PlayerMotionMatch& current,
                             PlayerMatchDiagnostics* diagnostics = nullptr) const;
private:
    friend class PlayerGaits;
    void build(const PlayerGaits& clips);
    static constexpr int samples = 24;
    struct Track {
        glm::vec2 velocity;
        float turnRate;
        std::array<glm::vec4, 2> trajectory;
        std::array<PlayerMotionFeatures, samples> frames;
    };
    std::vector<Track> tracks_;
};

// Per-actor history. Search on the playback clock, then advance both
// sides of a transition with the actual step planner's phase.
class PlayerMotionMatcher {
public:
    void apply(PlayerGaitPose& gait, const PlayerGaits& clips, const PlayerLocomotionPose& previous,
               glm::vec3 root, glm::vec3 velocity, float yaw, float phase, PlayerStepContacts contacts, float dt);
    const PlayerTransition& transition() const { return transition_; }
    const PlayerMatchDiagnostics& diagnostics() const { return diagnostics_; }
private:
    PlayerMatchDiagnostics diagnostics_;
    PlayerMotionMatch from_, to_;
    PlayerTransition transition_;
    glm::vec2 velocity_{};
    glm::vec3 root_{}, pelvis_{};
    std::array<glm::vec3, 2> soles_{};
    std::array<glm::quat, 2> arms_{}, forearms_{};
    float lastDt_ = 0, elapsed_ = 0, acceleration_ = 0, turnRate_ = 0, lastYaw_ = 0;
};
} // namespace viewer
