#pragma once

#include "door_interaction.hpp"
#include "object_interaction.hpp"
#include "player_attributes.hpp"

namespace viewer {
class GroundItems;
// Object handling: hold left to drag and release to drop; hold right to rotate.
// The throw action charges a throw/push, automatically released after two seconds.
// Call cancel when unequipped or input is suspended.
// Input timestamps use one monotonic clock in seconds, independent of dt.
class PlayerInteraction {
public:
    bool grabbing() const { return doors_.grabbing() || objects_.grabbing(); }
    bool charging() const { return chargeStarted_.has_value(); }
    bool rotating() const { return objects_.rotating(); }
    std::optional<std::uint32_t> grabbedWindow() const { return doors_.grabbedWindow(); }
    std::optional<std::size_t> grabbedDoor() const { return doors_.grabbedDoor(); }
    std::optional<DoorInteraction::VehicleGrip> grabbedPanel() const { return doors_.grabbedPanel(); }
    std::optional<glm::vec3> panelPoint() const { return doors_.panelPoint(); }
    std::optional<std::size_t> heldBox() const { return objects_.heldBox(); }
    std::optional<PhysicsProp> heldProp() const { return objects_.heldProp(); }
    const std::optional<PhysicsProp>& thrownProp() const { return thrownProp_; }
    std::optional<HeldPropGrip> heldGrip() const { return objects_.heldGrip(); }
    // Sample arm strength once when a throw starts, including automatic release.
    bool press(Hand hand, const Camera& camera, DoorLayer& doors, BoxLayer& boxes,
               const CollisionWorld& world, double seconds, const PlayerAttributes& attributes = {});
    void release(Hand hand, const Camera& camera, DoorLayer& doors, BoxLayer& boxes,
                 const CollisionWorld& world, double seconds);
    void cancel();
    void setCraftingMode(bool enabled, GroundItems* ground = nullptr);
    bool craftingMode() const { return objects_.craftingMode(); }
    void endCraftingDrag(const Camera& camera) { objects_.endCraftingDrag(&camera); doors_.release(); }
    bool takeNailDriven() { return objects_.takeNailDriven(); }
    bool beginSetGrip(const Camera& camera) { chargeStarted_.reset(); doors_.release(); return objects_.beginSetGrip(camera); }
    void finishSetGrip() { objects_.finishSetGrip(); }
    bool settingGrip() const { return objects_.settingGrip(); }
    bool grip(const Camera& camera, BoxLayer& boxes, const PhysicsProp& prop) {
        if (craftingMode()) { chargeStarted_.reset(); doors_.release(); }
        else cancel();
        return objects_.grip(camera, boxes, prop);
    }
    // Freehand look follows the drag at half speed. Panels keep pitch fixed.
    void look(Camera& camera, float dx, float dy);
    // Detached cursor or a server command that already contains the view angles.
    void moveGrip(float dx, float dy);
    bool adjustDistance(float wheel) { return objects_.adjustDistance(wheel); }
    // After direct grabs and inventory retrieval, before the next physics step.
    void updateGripStrength(const PlayerHealth& health) { objects_.updateGripStrength(health); }
    void update(const Camera& camera, float dt, DoorLayer& doors, BoxLayer& boxes,
                const CollisionWorld& world, double seconds);
private:
    DoorInteraction doors_;
    ObjectInteraction objects_;
    std::optional<double> chargeStarted_;
    std::optional<PhysicsProp> thrownProp_;
    bool chargingGrip_ = false;
    float throwSpeedScale_ = 1;
};
} // namespace viewer
