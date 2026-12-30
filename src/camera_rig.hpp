#pragma once

#include "camera.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"

#include <optional>

namespace viewer {

enum class CameraMode { FreeFly, Walking };

// Mode transitions and camera/controller synchronization live outside GLFW
// callbacks. Rendering only sees a Camera, never player physics or GIS data.
class CameraRig {
public:
    CameraRig(const CollisionWorld& world, glm::vec3 minimum, glm::vec3 maximum, float aspect);
    // F9 preserves a clear camera position and falls; an explicit eye requests
    // safe ground placement (used by --fps/--spawn). Failed transitions are atomic.
    bool enterWalking(std::optional<glm::vec3> preferredEye = std::nullopt);
    // Adopt a collision-checked vehicle exit without searching for another spawn.
    void resumeWalking(const FPSState& state);
    void enterFreeFly();
    void frame(float aspect);
    PlayerLanding update(float dt, float forward, float right, float up, bool run, bool jump,
                         bool crouch = false, bool toggleProne = false, float swingMovementScale = 1, float lean = 0);
    Camera& camera() { return camera_; }
    const Camera& camera() const { return camera_; }
    FPSController& player() { return player_; }
    const FPSController& player() const { return player_; }
    const PlayerExertion& exertion() const { return player_.exertion(); }
    void spendCombatStamina(float amount) { player_.spendCombatStamina(amount); }
    void restSleeping(float dt) { player_.restSleeping(dt); }
    void setDayLengthSeconds(double seconds) { player_.setDayLengthSeconds(seconds); }
    void setMovementHealth(const PlayerHealth& health) { player_.setMovementHealth(health); }
    void setMovementAttributes(const PlayerAttributes& attributes) { player_.setMovementAttributes(attributes); }
    void setEquipmentMassKg(float kilograms) { player_.setEquipmentMassKg(kilograms); }
    void setOccupantState(const FPSState& state) { player_.restoreMovement(state); }
    void restSeated(float dt, bool submerged = false) { player_.restSeated(dt, submerged); }
    CameraMode mode() const { return mode_; }
    bool walking() const { return mode_ == CameraMode::Walking; }
    bool hasPlayer() const { return hasPlayer_; }
    const char* modeName() const { return walking() ? "FPS walking" : "Free-fly"; }
    float speed(bool run = false) const;

private:
    const CollisionWorld& world_;
    glm::vec3 minimum_, maximum_;
    Camera camera_;
    FPSController player_;
    CameraMode mode_ = CameraMode::FreeFly;
    bool hasPlayer_ = false;
};

} // namespace viewer
