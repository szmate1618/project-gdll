#pragma once

#include "box_layer.hpp"
#include "vehicle_traction.hpp"
#include "vehicle_config.hpp"
#include "vehicle_damage.hpp"
#include "vehicle_panels.hpp"
#include "vehicle_powertrain.hpp"
#include "vehicle_horn.hpp"
#include "noise.hpp"
#include <array>
#include <map>

namespace viewer {
struct VehicleCollision;
class WaterWorld;
struct VehicleWaterState {
    float fill = 0; // Fraction of the cabin height occupied by water.
    bool stalled = false;
};
// Runtime meters, Y up; the car's local forward is -Z, wheel axle is X.
// Parked cars use one static compound. Four suspension points carry four
// rolling tires, or six on the Ural with a tandem pair on each rear point.
// The shared physics world must outlive this layer.
struct VehiclePose {
    BoxPose chassis; // Pivot and inertia bounds. Use the collision profile for contacts.
    std::array<glm::mat4, 4> wheels; // Suspension centers and spin, FL/FR/RL/RR.
    bool brakeLights = false, reverseLights = false;
    VehicleDamage damage{};
    VehicleWaterState water{};
    VehiclePanels panels{};
};
std::optional<float> vehicleCabinLevel(const VehicleConfig& config, const VehiclePose& pose);
class VehicleLayer {
public:
    explicit VehicleLayer(std::shared_ptr<PhysicsWorld> world, std::vector<VehicleConfig> types = {VehicleConfig{}});
    ~VehicleLayer();
    VehicleLayer(const VehicleLayer&) = delete;
    VehicleLayer& operator=(const VehicleLayer&) = delete;
    std::size_t add(glm::vec3 center, float yawRadians = 0, std::size_t type = 0);
    std::size_t add(glm::vec3 center, glm::quat rotation, std::size_t type = 0);
    std::size_t type(std::size_t car) const;
    const VehicleConfig& config(std::size_t car) const;
    const VehicleCollision& collision(std::size_t car) const;
    const VehicleConfig& typeConfig(std::size_t type) const;
    std::size_t typeCount() const;
    // Lifetime identity survives address reuse. Revisions also cover wheels,
    // damage, rear lights and explicit multiplayer poses while physics is not stepped.
    std::uint64_t instanceId() const;
    std::uint64_t poseRevision(std::size_t car) const;
    std::size_t count() const;
    std::shared_ptr<PhysicsWorld> physicsWorld() const;
    // Driver occupancy keeps detailed physics active. After release, brake and
    // settle before returning to static contacts; passengers do not activate it.
    void setDriven(std::size_t car, bool driven);
    // Seat owners report the first entry and last exit, independently of
    // the ignition. Loaded props and bodies can keep the cabin open to physics.
    void setCabinOccupied(std::size_t car, bool occupied);
    // Fit a loose item in the seated operator's cab, with overflow on the
    // open deck. Returns a world pose only for vehicles with a fitted cabin.
    std::optional<BoxPose> cabinDrop(std::size_t car, std::size_t seat, glm::vec3 size) const;
    bool simulating(std::size_t car) const;
    const std::vector<std::size_t>& simulatedCars() const;
    VehiclePose pose(std::size_t car) const;
    // Each car starts silent. Entering and leaving preserve the shared switch.
    bool radioOn(std::size_t car) const;
    void toggleRadio(std::size_t car);
    void setRadioOn(std::size_t car, bool on);
    // Authority refreshes the horn while held. Only the onset emits AI noise.
    std::optional<NoiseEvent> pressHorn(std::size_t car);
    bool hornOn(std::size_t car) const { return horns_.count(car) != 0; }
    void setReplicatedHorn(std::size_t car, bool on);
    HornMix hornMix(glm::vec3 listener) const;
    const VehiclePanels& panels(std::size_t car) const;
    const VehiclePanelLayout& panelLayout(std::size_t car) const;
    std::vector<std::size_t> panelCandidates(glm::vec3 origin, glm::vec3 end, float padding) const;
    // Only the inside window control targets the fully raised pane footprint.
    std::optional<VehiclePanelHit> panelHit(glm::vec3 origin, glm::vec3 direction, float reach,
                                            std::optional<std::size_t> raisedGlassCar = {}) const;
    // World-space segment. Look through glass and openings on both sides of the cabin.
    bool blocksSight(glm::vec3 origin, glm::vec3 target) const;
    void movePanel(std::size_t car, VehiclePart part, std::uint8_t travel);
    bool breakPane(std::size_t car, VehiclePart part);
    // A single confirmed hand contact. Success means this blow broke the pane.
    bool strikePane(std::size_t car, VehiclePart part);
    // Replicated rigid poses. World velocity at the centre of mass (m/s)
    // and the client's estimated chassis angular velocity (rad/s).
    void setPose(std::size_t car, const VehiclePose& pose, glm::vec3 velocity, glm::vec3 angularVelocity = {});
    // Authority respawn. Discard driver inputs, gear changes and suspension
    // physics immediately, even when the previous driver was still moving.
    void resetParked(std::size_t car, const VehiclePose& start);
    glm::vec3 velocity(std::size_t car) const;
    glm::vec3 pointVelocity(std::size_t car, glm::vec3 point) const;
    // Authority only. Local metres relative to the chassis at the time of contact.
    void damageAt(std::size_t car, glm::vec3 local, float closingSpeed, float otherKg = 0);
    void applyImpulse(std::size_t car, glm::vec3 impulse, glm::vec3 point);
    // Passive contact reaction, opposite a unit normal. Stops closing motion at
    // the contact point without reversing it, including angular response.
    float contactInverseMass(std::size_t car, glm::vec3 normal, glm::vec3 point) const;
    void applyContactResistance(std::size_t car, glm::vec3 normal, float impulse, glm::vec3 point);
    // Latest authority-side engine/gearbox state; replica poses do not simulate it.
    VehiclePowertrainState powertrain(std::size_t car) const;
    std::optional<std::size_t> carForBody(b3BodyId body) const;
    // W/S throttle (+forward/-reverse), D/A steering (+right), Space brake.
    void drive(std::size_t car, float throttle, float steering, bool brake);
    // Wake parked cars in moving vehicles' swept bounds, then update controls.
    // Run before nearby scene/door preparation and each shared fixed solve.
    void beforeStep(float seconds, const WaterWorld* water = nullptr);
    std::array<WheelTraction, 4> wheelTraction(std::size_t car) const; // Per suspension point, combined on tandems.
    int groundedWheels(std::size_t car) const; // Actual supported tires, 0 to 6.
    bool overlaps(glm::vec3 minimum, glm::vec3 maximum) const;
    void appendContacts(glm::vec3 feet, float radius, float height, float skin,
                        std::vector<Contact>& contacts, std::optional<std::size_t> throughOpening = {}) const;
    void appendContacts(const CollisionBox& box, float skin, std::vector<Contact>& contacts,
                        std::size_t omitCar = SIZE_MAX) const;
    std::optional<GroundHit> groundAt(float x, float z, float minY, float maxY,
                                      std::size_t* supportingCar = nullptr) const;
    // Top edge of a covered cargo gate approached from the road or deck.
    std::optional<glm::vec3> tailgate(glm::vec3 feet, glm::vec3 forward, float reach) const;
    static Model geometry(); // Exactly one box and one 12-sided tire mesh.
    static constexpr float wheelRadius = .36f, wheelWidth = .24f;
private:
    void captureDamage();
    void advanceHorns(float seconds);
    std::map<std::size_t, float> horns_; // Active cars only, seconds until release.
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
