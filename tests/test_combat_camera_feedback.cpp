#include "combat_camera_feedback.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Camera rest() {
    viewer::Camera camera; camera.setPosition({0, 1.7f, 0}); camera.setOrientation(-90, 0); return camera;
}
bool unchanged(const viewer::Camera& a, const viewer::Camera& b) {
    return a.position() == b.position() && a.yawDegrees() == b.yawDegrees() &&
        a.pitchDegrees() == b.pitchDegrees() && a.rollDegrees() == b.rollDegrees();
}
void profilesAndRecovery() {
    const auto base = rest(); viewer::CombatCameraFeedback small, large;
    small.meleeHit(10); large.receivedHit({1, 0, 0}, 10);
    require(unchanged(small.camera(base, 10), base) && unchanged(large.camera(base, 10), base),
        "An impact must start continuously at the unmodified camera");
    const auto jolt = small.camera(base, 10.012), sway = large.camera(base, 10.14);
    require(std::abs(jolt.pitchDegrees()) > .01f && std::abs(jolt.pitchDegrees()) < .3f,
        "A landed melee hit needs a low amplitude jolt");
    require(sway.rollDegrees() > 2 && sway.yawDegrees() > base.yawDegrees() + 1 && sway.position().x > .03f,
        "An incoming hit must sway in its world-space travel direction");
    require(unchanged(small.camera(base, 10.2), base) && !unchanged(large.camera(base, 10.2), base),
        "Outgoing feedback must recover substantially faster than incoming sway");
    require(unchanged(large.camera(base, 11), base) && unchanged(small.camera(base, 100), base),
        "Effects must return exactly to rest, including after a frame stall");
    require(unchanged(base, rest()), "Sampling feedback must never alter the input camera");
    // Repeated sampling at arbitrary frame rates cannot integrate or amplify it.
    for (int i = 0; i < 144; ++i) large.camera(base, 10 + i / 144.);
    require(unchanged(large.camera(base, 10.14), sway), "Camera feedback depends on render cadence");
}
void directionsAndRoll() {
    const auto base = rest(); viewer::CombatCameraFeedback left, front, rear;
    left.receivedHit({-1, 0, 0}, 1); front.receivedHit({0, 0, 1}, 1); rear.receivedHit({0, 0, -1}, 1);
    require(left.camera(base, 1.14).rollDegrees() < -2 && left.camera(base, 1.14).position().x < 0,
        "Opposite-side hits must reverse lateral sway");
    require(front.camera(base, 1.14).pitchDegrees() > 2 && rear.camera(base, 1.14).pitchDegrees() < -2,
        "Front and rear impacts must rock the view in opposite directions");
    auto turned = base; turned.setOrientation(0, 0);
    require(left.camera(turned, 1.14).pitchDegrees() > 2, "World-space impacts must remain directional after turning");
    auto rolled = base; rolled.setRollDegrees(20);
    const auto point = base.position() + glm::vec3(0, 1, -5);
    const auto projected = glm::vec3(rolled.view() * glm::vec4(point, 1));
    require(projected.x < 0 && projected.y > 0 && rolled.direction() == base.direction(),
        "Camera roll must tilt the view without changing its center aim ray");
}
void confirmationsAndBounds() {
    const auto base = rest(); viewer::CombatCameraFeedback feedback;
    viewer::CombatFeedbackState state; state.meleeHits = 3; state.receivedHits = 2;
    feedback.reconcile(state, 1);
    require(unchanged(feedback.camera(base, 1.1), base), "Joining must not replay historical hits");
    ++state.meleeHits; feedback.reconcile(state, 2);
    const auto once = feedback.camera(base, 2.03);
    feedback.reconcile(state, 2.02); feedback.reconcile({}, 2.025);
    require(unchanged(feedback.camera(base, 2.03), once), "Repeated or older snapshots replayed feedback");
    state.receivedHits += 2; state.receivedDirection = {-1, 0, 0}; feedback.reconcile(state, 3);
    require(feedback.camera(base, 3.14).rollDegrees() < -2, "Confirmed damage lost its incoming direction");
    for (int i = 0; i < 100; ++i) feedback.receivedHit({1, 0, 0}, 4);
    const auto crowded = feedback.camera(base, 4.14);
    require(std::abs(crowded.rollDegrees()) <= 5 && glm::distance(crowded.position(), base.position()) <= .06001f,
        "Overlapping horde hits must have bounded amplitude");
    feedback.receivedHit({std::numeric_limits<float>::quiet_NaN(), 0, 0}, 5);
    feedback.meleeHit(std::numeric_limits<double>::infinity());
    require(unchanged(feedback.camera(base, 5.1), base), "Invalid events corrupted camera recovery");
    ++state.deflections;
    feedback.reconcile(state, 6);
    const auto stopped = feedback.camera(base, 6.028);
    require(glm::dot(stopped.position()-base.position(), base.direction()) < -.01f,
            "A confirmed block must briefly move the view back");
    feedback.reconcile(state, 6.05);
    require(unchanged(feedback.camera(base, 6.19), base), "Repeating a block extended camera feedback");
}
}
int main() {
    try { profilesAndRecovery(); directionsAndRoll(); confirmationsAndBounds();
        std::cout << "Combat camera feedback tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
