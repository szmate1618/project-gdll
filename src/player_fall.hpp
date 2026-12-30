#pragma once

#include "fps_controller.hpp"
#include "zombie_skeleton.hpp"
#include <array>
#include <memory>

namespace viewer {
class Camera;
class PhysicsWorld;
class PhysicsScene;
class PlayerVitals;

// Skin transforms from the player's metre-scale bind pose into world space.
// Same ordering as the physical bodies of a fallen campaign operator.
struct PhysicalPlayerPose {
    std::array<glm::mat4, ragdollPartCount> parts{};
    glm::vec3 eye() const;
    void applyCamera(Camera& camera) const;
};
PhysicalPlayerPose interpolatePhysicalPose(const PhysicalPlayerPose& a, const PhysicalPlayerPose& b, float t);

// One authority-side owner per player. There is no Box3D rig during ordinary
// movement. Input may run twice in one tick, the shared physics solve runs once.
class PlayerFall {
public:
    PlayerFall();
    ~PlayerFall();
    PlayerFall(PlayerFall&&) noexcept;
    PlayerFall& operator=(PlayerFall&&) noexcept;
    void reset();
    bool active() const { return bool(live_); }
    // Returns true when physics takes ownership of movement and actions.
    bool input(float seconds, const FPSInput& input, bool launched, FPSController& player,
               const CollisionWorld& world, const std::shared_ptr<PhysicsWorld>& physics);
    void prepare(PhysicsScene& scene);
    void finish(float seconds, FPSController& player, PlayerVitals& vitals, const CollisionWorld& world);
    const PhysicalPlayerPose& pose() const;
    glm::vec3 velocity() const;
private:
    struct Live;
    std::unique_ptr<Live> live_;
    glm::vec2 slip_{0};
};
} // namespace viewer
