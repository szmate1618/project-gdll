#include "camera_rig.hpp"

#include <iostream>

namespace viewer {

CameraRig::CameraRig(const CollisionWorld& world, glm::vec3 minimum,
                     glm::vec3 maximum, float aspect)
    : world_(world), minimum_(minimum), maximum_(maximum) {
    camera_.frame(minimum, maximum, aspect);
}

bool CameraRig::enterWalking(std::optional<glm::vec3> preferredEye) {
    if (walking() && !preferredEye) return true;
    // Construct a candidate first: failed placement cannot disturb a running
    // controller or change the current camera mode.
    FPSController candidate(player_.config());
    const auto eye = preferredEye.value_or(camera_.position());
    const bool falling = !preferredEye && candidate.startFalling(eye, world_);
    if (!falling && !candidate.spawn(eye, world_)) {
        std::cerr << "Cannot enter FPS mode: no clear, walkable spawn found. "
                  << "Fly near open ground or use --spawn X Z.\n";
        return false;
    }
    auto state = candidate.movementState();
    state.exertion = player_.exertion();
    state.injuryMovement = player_.movementState().injuryMovement;
    state.attributes = player_.movementState().attributes;
    state.equipmentMassKg = player_.movementState().equipmentMassKg;
    resumeWalking(state);
    const auto feet = player_.feet();
    std::cout << "Camera mode: FPS walking; feet (" << feet.x << ", " << feet.y << ", " << feet.z
              << "); eye height " << player_.config().eyeHeight << " m\n";
    return true;
}

void CameraRig::resumeWalking(const FPSState& state) {
    player_.restoreMovement(state);
    hasPlayer_ = true;
    camera_.setPosition(player_.eyePosition());
    mode_ = CameraMode::Walking;
}

void CameraRig::enterFreeFly() {
    if (mode_ != CameraMode::FreeFly) {
        mode_ = CameraMode::FreeFly;
        camera_.setRollDegrees(0);
        std::cout << "Camera mode: Free-fly\n";
    }
}

void CameraRig::frame(float aspect) {
    if (!walking()) camera_.frame(minimum_, maximum_, aspect);
}

PlayerLanding CameraRig::update(float dt, float forward, float right, float up, bool run, bool jump,
                                bool crouch, bool toggleProne, float swingMovementScale, float lean) {
    if (walking()) {
        const auto landing = player_.update(dt, {forward, right, camera_.yawDegrees(), run, jump,
            crouch, toggleProne, swingMovementScale, lean, camera_.pitchDegrees()}, world_);
        camera_.setPosition(player_.eyePosition());
        camera_.setRollDegrees(8.f * player_.lean());
        return landing;
    }
    camera_.move(forward, right, up, dt, run);
    return {};
}

float CameraRig::speed(bool run) const {
    if (!walking()) return camera_.speed();
    return player_.movementSpeed(run);
}

} // namespace viewer
