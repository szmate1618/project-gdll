#pragma once
#include "weapon_motion.hpp"
#include <limits>

namespace viewer {
// Eye-local drag direction: X right, Y up. Elapsed values use canonical
// animation seconds, scaled from wall time by the swing's playback rate.
// Negative elapsed means idle.
struct SwordPose {
    glm::vec2 direction{1, 0};
    float elapsed = -1;
    float stoppedElapsed = -1; // Axe contact: freeze the cut here, then recover to guard.
};
constexpr float swordWindupSeconds = .09f;
constexpr float swordCutArcDegrees = 180.f; // Start 90 degrees opposite the drag; finish 90 degrees along it.
// Preserve the original 130-degree / 0.26-second angular speed and 0.20-second recovery.
constexpr float swordCutSeconds = .26f * (swordCutArcDegrees / 130.f);
constexpr float swordDurationSeconds = swordWindupSeconds + swordCutSeconds + .20f;
constexpr float swordBladeBase = 0.f, swordBladeTip = 1.04f;

// Hold and drag 12 fresh mouse pixels after recovery for each cut. Releasing
// does not interrupt a cut; cancellation requires a real release to rearm.
class SwordMelee {
public:
    void trigger(bool held);
    void drag(glm::vec2 pixels);
    bool update(double seconds); // True once when a drag starts a cut.
    void cancel();
    void stopAt(float elapsed);
    // Apply to the next cut; an active cut retains its speed through recovery.
    void setPlaybackRate(float rate);
    float playbackRate() const { return playbackRate_; }
    // Unbounded canonical time, including after recovery for coarse contact updates.
    double elapsed(double seconds) const { return (seconds - startedAt_) * playbackRate_; }
    SwordPose pose(double seconds) const;
    double startedAt() const { return startedAt_; }
private:
    bool held_ = false, armed_ = false;
    glm::vec2 drag_{0}, direction_{1, 0};
    double startedAt_ = -std::numeric_limits<double>::infinity();
    float stoppedElapsed_ = -1;
    float nextPlaybackRate_ = 1, playbackRate_ = 1;
};
glm::mat4 swordRestPose();
WeaponMotionPose swordMotion(const SwordPose& pose);
glm::mat4 swordTransform(const SwordPose& pose);
// Continue a sampled authoritative pose, retaining an axe's contact clamp.
SwordPose advanceMeleePose(SwordPose pose, double secondsSinceSample, float playbackRate = 1);
} // namespace viewer
