#pragma once
#include "weapon_motion.hpp"
#include <cstdint>
#include <limits>

namespace viewer {
enum class MeleeAttack : std::uint8_t { Swing, Thrust };
// Eye-local drag direction (X right, Y up). A thrust uses the unit pair
// (cos yaw, sin yaw) for its aim, with (1,0) straight ahead. Elapsed values use canonical
// animation seconds, scaled from wall time by the swing's playback rate.
// Negative elapsed means idle.
struct SwordPose {
    glm::vec2 direction{1, 0};
    float elapsed = -1;
    float stoppedElapsed = -1; // Solid contact: hold the strike here, then recover to guard.
    MeleeAttack attack = MeleeAttack::Swing;
    float playbackRate = 1; // Latched speed, shared with authoritative playback.
};
constexpr float swordWindupSeconds = .09f;
constexpr float swordCutArcDegrees = 180.f; // Start 90 degrees opposite the drag; finish 90 degrees along it.
// Preserve the original 130-degree / 0.26-second angular speed and 0.20-second recovery.
constexpr float swordCutSeconds = .26f * (swordCutArcDegrees / 130.f);
constexpr float swordDurationSeconds = swordWindupSeconds + swordCutSeconds + .20f;
constexpr float swordBladeBase = 0.f, swordBladeTip = 1.04f;

// Hold and drag 12 fresh mouse pixels for a cut, or press secondary to thrust.
// Both share recovery. Releasing does not interrupt an attack; cancellation
// requires a real release to rearm.
class SwordMelee {
public:
    void trigger(bool held);
    void thrust(bool held, bool repeat = false); // Latch repeat on the press until release or cancellation.
    void drag(glm::vec2 pixels);
    // Aim error in radians, sampled once on an accepted gesture.
    bool update(double seconds, float speedScale = 1, float aimError = 0);
    MeleeAttack attack() const { return attack_; }
    void cancel();
    void stopAt(float elapsed);
    // Apply to the next cut; an active cut retains its speed through recovery.
    void setPlaybackRate(float rate);
    void setThrustPlaybackRate(float rate);
    // Prediction has its own input and attack clock. Only the next attack's
    // rates come from the equipped weapon.
    void copyPlaybackRatesFrom(const SwordMelee& weapon) {
        nextPlaybackRate_ = weapon.nextPlaybackRate_;
        nextThrustPlaybackRate_ = weapon.nextThrustPlaybackRate_;
    }
    float playbackRate() const { return playbackRate_; }
    // Unbounded canonical time, including after recovery for coarse contact updates.
    double elapsed(double seconds) const { return (seconds - startedAt_) * playbackRate_; }
    SwordPose pose(double seconds) const;
    double startedAt() const { return startedAt_; }
private:
    bool held_ = false, armed_ = false;
    bool thrustHeld_ = false, thrustPressed_ = false, repeatThrust_ = false;
    MeleeAttack attack_ = MeleeAttack::Swing;
    glm::vec2 drag_{0}, direction_{1, 0};
    double startedAt_ = -std::numeric_limits<double>::infinity();
    float stoppedElapsed_ = -1;
    float nextPlaybackRate_ = 1, playbackRate_ = 1;
    float nextThrustPlaybackRate_ = 1;
};
glm::mat4 swordRestPose();
enum class MeleeGuard { Sword, Knife, Axe, HuntingKnife };
WeaponMotionPose swordMotion(const SwordPose& pose, MeleeGuard guard = MeleeGuard::Sword);
glm::mat4 swordTransform(const SwordPose& pose);
// Continue a sampled authoritative pose, retaining its solid-contact clamp.
SwordPose advanceMeleePose(SwordPose pose, double secondsSinceSample, float playbackRate = 1);
} // namespace viewer
