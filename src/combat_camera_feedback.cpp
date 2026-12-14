#include "combat_camera_feedback.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
float smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }
float pulse(float elapsed, float peak, float duration) {
    if (elapsed < 0 || elapsed >= duration) return 0;
    return elapsed < peak ? smooth(elapsed / peak) : 1 - smooth((elapsed - peak) / (duration - peak));
}
}

void CombatCameraFeedback::meleeHit(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) return;
    impacts_[next_++ % impacts_.size()] = {seconds, {}, false};
}
void CombatCameraFeedback::deflection(double seconds) {
    if (std::isfinite(seconds) && seconds >= 0)
        impacts_[next_++ % impacts_.size()] = {seconds, {}, false, true};
}
void CombatCameraFeedback::receivedHit(glm::vec3 direction, double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || !std::isfinite(direction.x) ||
        !std::isfinite(direction.y) || !std::isfinite(direction.z)) return;
    const float length = glm::length(direction);
    if (!std::isfinite(length)) return;
    if (length > 1e-6f) direction /= length;
    impacts_[next_++ % impacts_.size()] = {seconds, direction, true};
}
void CombatCameraFeedback::reconcile(const CombatFeedbackState& state, double seconds) {
    if (ready_) {
        if (state.meleeHits > meleeHits_) meleeHit(seconds);
        if (state.deflections > deflections_) deflection(seconds);
        if (state.receivedHits > receivedHits_) receivedHit(state.receivedDirection, seconds);
    }
    meleeHits_ = std::max(meleeHits_, state.meleeHits);
    deflections_ = std::max(deflections_, state.deflections);
    receivedHits_ = std::max(receivedHits_, state.receivedHits);
    ready_ = true;
}
Camera CombatCameraFeedback::camera(const Camera& input, double seconds) const {
    if (!std::isfinite(seconds)) return input;
    const auto forward = input.direction();
    const auto right = glm::vec3(-std::sin(glm::radians(input.yawDegrees())), 0,
                                 std::cos(glm::radians(input.yawDegrees())));
    const auto up = glm::cross(right, forward);
    glm::vec3 angles(0), offset(0); // Degrees: pitch, yaw, roll. Offset in world meters.
    for (const auto& impact : impacts_) {
        if (impact.seconds < 0) continue;
        const float elapsed = float(seconds - impact.seconds);
        if (impact.deflected) {
            const float weight = pulse(elapsed, .028f, .18f);
            offset -= forward * (.016f * weight);
            angles += glm::vec3(-.42f, 0, .13f) * weight;
        } else if (impact.incoming) {
            const float weight = pulse(elapsed, .14f, .85f);
            if (weight == 0) continue;
            const auto direction = impact.direction == glm::vec3(0) ? -forward : impact.direction;
            const float lateral = glm::dot(direction, right);
            angles += glm::vec3(-2.4f * glm::dot(direction, forward) + .8f * glm::dot(direction, up),
                                1.6f * lateral, 2.4f * lateral) * weight;
            offset += direction * (.035f * weight);
        } else {
            const float weight = pulse(elapsed, .012f, .14f);
            if (weight == 0) continue;
            const float ripple = std::cos(elapsed * 95.f);
            angles += glm::vec3(.22f, -.10f, .12f) * (weight * ripple);
        }
    }
    // Repeated horde hits can overlap, but cannot throw the view arbitrarily far.
    angles = glm::clamp(angles, glm::vec3(-5), glm::vec3(5));
    const float travel = glm::length(offset);
    if (travel > .06f) offset *= .06f / travel;
    if (angles == glm::vec3(0) && offset == glm::vec3(0)) return input;
    auto result = input;
    result.setPosition(input.position() + offset);
    result.setOrientation(input.yawDegrees() + angles.y, input.pitchDegrees() + angles.x);
    result.setRollDegrees(input.rollDegrees() + angles.z);
    return result;
}
} // namespace viewer
