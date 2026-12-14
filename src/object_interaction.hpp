#pragma once

#include "box_layer.hpp"
#include "camera.hpp"
#include "physics_prop.hpp"
#include "physics_grab.hpp"

namespace viewer {
class CollisionWorld;
class NailInteraction;
class BindingInteraction;
class GripInteraction;
class PlayerHealth;
enum class Hand { Left, Right, Throw }; // Grip, rotate, and charged throw/push actions.
struct HeldPropGrip {
    PhysicsProp prop;
    glm::vec3 localPoint; // Metres from the body origin, in its current local frame.
};

// One persistent prop grip. The ordinary BoxLayer must outlive the grip.
class ObjectInteraction {
public:
    static constexpr float maximumLiftForce=180.f; // N of vertical lift; heavier props can only be dragged.
    static constexpr float maximumLiftMass=maximumLiftForce/9.8f;
    bool press(const Camera& camera, BoxLayer& boxes, const CollisionWorld& world);
    bool grip(const Camera& camera, BoxLayer& boxes, const PhysicsProp& prop);
    void updateGripStrength(const PlayerHealth& health);
    void cancel(); // Releases input; crafting poses remain parked.
    void drop(); // Explicit drop/throw also releases a suspended crafting pose.
    void setCraftingMode(bool enabled, NailInteraction* nails = nullptr, BindingInteraction* bindings = nullptr,GripInteraction* grips=nullptr);
    bool beginSetGrip(const Camera&);
    void finishSetGrip();
    bool settingGrip() const;
    bool craftingMode() const { return crafting_; }
    // Explicit mouse releases carry the final ray. Switching tools parks the current pose.
    void endCraftingDrag(const Camera* releaseCamera = nullptr);
    bool takeNailDriven();
    bool grabbing() const { return settingGrip() || heldProp().has_value(); }
    std::optional<std::size_t> heldBox() const;
    std::optional<PhysicsProp> heldProp() const;
    std::optional<HeldPropGrip> heldGrip() const;
    // Positive dy moves upward in world Y; dx follows the grab's camera right.
    void moveMouse(float dx, float dy);
    bool adjustDistance(float wheel); // Positive wheel moves an active drag farther away; 0.35–3 m.
    bool beginRotation(const Camera& camera);
    bool beginRotation(const Camera& camera, BoxLayer& boxes, const CollisionWorld& world);
    void endRotation();
    bool rotating() const;
    void rotateMouse(float dx, float dy);
    void update(const Camera& camera, float dt);
    static float rayReach(glm::vec3 direction); // Normalized ray: 1.5 m horizontal, 2 m vertical.
private:
    void setCraftingPoint(glm::vec3 localPoint);
    struct Rotation {
        glm::quat initial;
        glm::vec3 right;
        float yaw = 0, pitch = 0; // Radians relative to the start of this drag.
    };
    struct Grab {
        BoxLayer* boxes;
        PhysicsProp prop;
        std::unique_ptr<PhysicsGrab> joint;
        glm::vec3 localPoint, eyeOffset, right;
        glm::vec2 drag{0};
        std::optional<Rotation> rotation;
        glm::vec3 target{0};
        glm::vec3 rayOrigin{0}, rayDirection{0};
    };
    std::optional<Grab> grab_;
    std::optional<PhysicsProp> selected_; // Last left-selected prop, validated again before reuse.
    bool rotationOnly_ = false;
    NailInteraction* nails_ = nullptr; // Borrowed from the world-owned GroundItems.
    BindingInteraction* bindings_ = nullptr;
    GripInteraction* grips_ = nullptr;
    std::uint64_t gripEditor_=0;
    std::optional<Rotation> gripRotation_;
    bool crafting_ = false, dragging_ = false, nailDriven_ = false;
    bool pendingDrive_ = false;
};
} // namespace viewer
