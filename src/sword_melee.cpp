#include "sword_melee.hpp"
#include "melee_swing.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
void SwordMelee::trigger(bool held) {
    if (held && !held_) { armed_ = true; drag_ = {}; }
    if (!held) { armed_ = false; drag_ = {}; }
    held_ = held;
}
void SwordMelee::thrust(bool held, bool repeat) {
    if (held && !thrustHeld_) {
        thrustPressed_ = true;
        repeatThrust_ = repeat;
    }
    if (!held) repeatThrust_ = false;
    thrustHeld_ = held;
}
void SwordMelee::drag(glm::vec2 pixels) {
    if (held_ && armed_ && std::isfinite(pixels.x) && std::isfinite(pixels.y))
        drag_ = glm::clamp(drag_ + pixels, glm::vec2(-2000), glm::vec2(2000));
}
bool SwordMelee::update(double seconds, float speedScale, float aimError) {
    if (!std::isfinite(seconds) || !std::isfinite(speedScale) || speedScale <= 0 || !std::isfinite(aimError)) return false;
    const bool thrust = thrustPressed_ || repeatThrust_;
    thrustPressed_ = false; // Presses during recovery are consumed, never queued.
    if (elapsed(seconds) < swordDurationSeconds) {
        drag_ = {}; // Recovery motion never queues or contributes to the next cut.
        return false;
    }
    if (!thrust && (!held_ || !armed_ || glm::length(drag_) < 12)) return false;
    attack_ = thrust ? MeleeAttack::Thrust : MeleeAttack::Swing;
    const auto aim = thrust ? glm::vec2(1,0) : glm::normalize(drag_);
    const auto side = glm::vec2(-aim.y,aim.x);
    direction_ = aim * std::cos(aimError) + side * std::sin(aimError);
    drag_ = {}; // Another cut needs fresh movement, even while the button stays held.
    startedAt_ = seconds;
    stoppedElapsed_ = -1;
    playbackRate_ = (thrust ? nextThrustPlaybackRate_ : nextPlaybackRate_) * speedScale;
    return true;
}
void SwordMelee::cancel() {
    armed_ = false; thrustPressed_ = repeatThrust_ = false; drag_ = {}; startedAt_ = -std::numeric_limits<double>::infinity();
    stoppedElapsed_ = -1;
    // Keep the physical hold latched until a real release.
}
void SwordMelee::stopAt(float elapsed) {
    if (std::isfinite(elapsed) && elapsed >= swordWindupSeconds &&
        elapsed <= swordWindupSeconds + swordCutSeconds &&
        (stoppedElapsed_ < 0 || elapsed < stoppedElapsed_)) stoppedElapsed_ = elapsed;
}
void SwordMelee::setPlaybackRate(float rate) {
    if (std::isfinite(rate) && rate > 0) nextPlaybackRate_ = rate;
}
void SwordMelee::setThrustPlaybackRate(float rate) {
    if (std::isfinite(rate) && rate > 0) nextThrustPlaybackRate_ = rate;
}
SwordPose SwordMelee::pose(double seconds) const {
    const double animationElapsed = elapsed(seconds);
    return {direction_, std::isfinite(animationElapsed) && animationElapsed >= 0 && animationElapsed < swordDurationSeconds ?
        static_cast<float>(animationElapsed) : -1.f, stoppedElapsed_, attack_, playbackRate_};
}
glm::mat4 swordRestPose() {
    return glm::translate(glm::mat4(1), {.30f, -.20f, -.95f}) *
        glm::rotate(glm::mat4(1), glm::radians(-25.f), glm::vec3(1, 0, 0));
}
WeaponMotionPose swordMotion(const SwordPose& pose, MeleeGuard stance) {
    WeaponMotionPose motion;
    const auto rest = swordRestPose();
    // A short handle can sit within bent-arm reach. Keep the blade upright
    // and blend into the common contact path before the damaging interval.
    // The axe cuts along local +X. Turn that edge forward at rest while
    // preserving the exact swept collider orientation throughout contact.
    const auto guard = stance == MeleeGuard::Axe ? glm::rotate(rest,glm::radians(90.f),glm::vec3(0,1,0)) :
        stance == MeleeGuard::Knife ? glm::translate(glm::mat4(1),{.21f,-.19f,-.60f}) *
        glm::rotate(glm::mat4(1),glm::radians(11.f),glm::vec3(1,0,0)) : rest;
    if (pose.elapsed < 0) {
        if (stance != MeleeGuard::Sword) motion.localTransform = glm::inverse(rest)*guard;
        return motion;
    }
    const float swingElapsed = pose.stoppedElapsed < 0 ? pose.elapsed : std::min(pose.elapsed, pose.stoppedElapsed);
    auto sampledPose = pose;
    sampledPose.elapsed = swingElapsed;
    const auto swing = sampleMeleeAttack(sampledPose).transform;
    float recovery = std::clamp((pose.elapsed - swordWindupSeconds - swordCutSeconds) /
        (swordDurationSeconds - swordWindupSeconds - swordCutSeconds), 0.f, 1.f);
    recovery = recovery * recovery * (3 - 2 * recovery);
    // Blend rigid rotations and positions back to guard after the damaging cut.
    if (stance != MeleeGuard::Sword && pose.elapsed < swordWindupSeconds)
        recovery = 1.f-glm::smoothstep(0.f,swordWindupSeconds,pose.elapsed);
    const auto rotation = glm::mat4_cast(glm::slerp(glm::quat_cast(swing), glm::quat_cast(guard), recovery));
    auto transform = rotation;
    transform[3] = glm::mix(swing[3], guard[3], recovery);
    motion.localTransform = glm::inverse(rest) * transform;
    return motion;
}
glm::mat4 swordTransform(const SwordPose& pose) {
    return animatedWeaponPose(swordRestPose(), swordMotion(pose));
}
SwordPose advanceMeleePose(SwordPose pose, double secondsSinceSample, float playbackRate) {
    if (pose.elapsed >= 0 && std::isfinite(secondsSinceSample) && std::isfinite(playbackRate) && playbackRate > 0)
        pose.elapsed += static_cast<float>(std::max(0.0, secondsSinceSample) * playbackRate);
    if (pose.elapsed >= swordDurationSeconds) pose.elapsed = -1;
    return pose;
}
} // namespace viewer
