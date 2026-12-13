#include "player_inertialization.hpp"

#include "player_gaits.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
glm::vec2 difference(glm::vec2 a, glm::vec2 b) { return a - b; }
glm::vec2 shift(glm::vec2 v, glm::vec2 offset) { return v + offset; }

// Shortest rotation vector in radians. A change of quaternion sign between
// two keys represents no motion, including near the half-turn seam.
glm::vec3 difference(glm::quat a, glm::quat b) {
    auto q = a * glm::conjugate(b);
    if (q.w < 0) q = -q;
    const glm::vec3 v(q.x, q.y, q.z);
    const float s = glm::length(v);
    return v * (s < .00001f ? 2.f : 2.f * std::atan2(s, q.w) / s);
}

glm::quat shift(glm::quat q, glm::vec3 offset) {
    const float angle = glm::length(offset);
    if (angle < .000001f) return q;
    return glm::normalize(glm::angleAxis(angle, offset / angle) * q);
}
} // namespace

template<class Pose, class Vector>
Pose PlayerInertialization::Channel<Pose, Vector>::advance(
    Pose next, Step step, Response response) {
    if (step.velocityInterval == 0) {
        target = shown = next;
        incoming = outgoing = {};
        remaining = 0;
        return shown;
    }

    // A jump faster than the joint can move gives us a new pose but
    // no useful estimate of its velocity.
    auto velocity = difference(next, target) / step.dt;
    const bool jump = glm::length(velocity) > response.speed;
    if (jump || (step.changing && glm::length(velocity - incoming) > response.acceleration * step.velocityInterval)) {
        if (jump) velocity = {};
        // Rebase on what was actually displayed even if an earlier
        // correction is still decaying. Never stack two corrections.
        offset = difference(shown, jump ? next : target);
        slope = outgoing - velocity;
        remaining = response.duration;
    }
    incoming = velocity;
    target = next;
    if (remaining <= 0) {
        outgoing = incoming;
        shown = next;
        return shown;
    }
    // Both terms reach zero with zero slope. Give the velocity difference
    // a faster falloff (t * u^4) to avoid flinging the arms past the target.
    // Keep the derivative for interruptions within this decay.
    remaining = std::max(0.f, remaining - step.dt);
    const float duration = response.duration;
    const float t = duration - remaining;
    const float u = remaining / duration;
    const float positionWeight = (3.f - 2.f * u) * u * u;
    const float velocityWeight = t * u * u * u * u;
    shown = shift(next, positionWeight * offset + velocityWeight * slope);
    outgoing = incoming - (6.f * u * (1.f - u) / duration) * offset + (5.f * u - 4.f) * u * u * u * slope;
    return shown;
}

void PlayerInertialization::apply(PlayerGaitPose& gait, float dt, bool changing) {
    if (dt <= 0 || !std::isfinite(dt)) return;
    // Acceleration and speed thresholds in radians (or metres) per second
    // squared and per second. Pelvis sway settles before the next contact.
    constexpr Response body{40.f, 9.f, .16f}, armSwing{80.f, 16.f, .16f}, sway{17.f, 8.f, .10f};
    // Keep watching for interruptions through the last crossfade and
    // its initial correction, including gaps between buffered snapshots.
    window_ = changing ? body.duration : std::max(0.f, window_ - dt);
    // Velocities span consecutive sample midpoints. Cap sensitivity to
    // sub-frame timing noise on high refresh rate clients.
    const Step step{dt, lastDt_ == 0 ? 0.f : std::max(.008f, .5f * (lastDt_ + dt)),
                    haveVelocity_ && window_ > 0};
    haveVelocity_ = lastDt_ > 0;
    lastDt_ = dt;

    const auto torso = gait.hips * gait.chest;
    const auto hips = hips_.advance(gait.hips, step, body);
    const auto chest = chest_.advance(torso, step, body);
    const auto head = head_.advance(torso * gait.head, step, body);
    gait.sway = sway_.advance(gait.sway, step, sway);
    // Work in the same frame for each bone so a shoulder correction doesn't
    // get applied twice to its elbow. Preserve untouched local keys exactly.
    gait.hips = hips;
    if (hips_.remaining > 0 || chest_.remaining > 0) gait.chest = glm::inverse(hips) * chest;
    if (chest_.remaining > 0 || head_.remaining > 0) gait.head = glm::inverse(chest) * head;
    for (int i = 0; i < 2; ++i) {
        auto& side = gait.sides[i];
        const auto upper = torso * side.arm;
        const auto arm = arms_[i].advance(upper, step, armSwing);
        const auto forearm = forearms_[i].advance(upper * side.forearm, step, armSwing);
        if (chest_.remaining > 0 || arms_[i].remaining > 0) side.arm = glm::inverse(chest) * arm;
        if (arms_[i].remaining > 0 || forearms_[i].remaining > 0) side.forearm = glm::inverse(arm) * forearm;
    }
}
} // namespace viewer
