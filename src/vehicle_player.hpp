#pragma once
#include "vehicle_layer.hpp"
#include "camera_rig.hpp"
#include <functional>

namespace viewer {
class PhysicsScene;
// Placement and local seat/camera state are separate from rigid bodies and rendering.
bool placeVehicleNear(VehicleLayer& cars, const CollisionWorld& world,
                      glm::vec3 preferredEye, glm::vec3 minimum, glm::vec3 maximum, std::size_t type = 0);
void prepareVehicleScene(const VehicleLayer& cars, PhysicsScene& scene);
glm::vec3 vehicleSeat(const BoxPose& chassis); // Default prototype driver seat.
glm::vec3 vehicleSeat(const VehicleLayer& cars, std::size_t car, std::size_t seat);
struct VehicleSeatRef { std::size_t car = 0, seat = 0; };
std::optional<VehicleSeatRef> vehicleEntry(const VehicleLayer& cars, glm::vec3 eye, const CollisionWorld& world,
    const std::function<bool(std::size_t, std::size_t)>& available = {});
inline bool vehicleMouthSubmerged(const VehicleLayer& cars, std::size_t car, glm::vec3 eye) {
    const auto level = vehicleCabinLevel(cars.config(car), cars.pose(car));
    return level && *level > eye.y - PlayerWater::mouthBelowEye;
}
std::optional<FPSState> vehicleExitState(const VehicleLayer& cars, std::size_t car, std::size_t seat,
                                        const CollisionWorld& world, const FPSController& player);
std::string vehicleEntryLabel(const VehicleLayer& cars, const VehicleSeatRef& entry);
std::vector<glm::vec3> vehicleExits(const VehicleLayer& cars, std::size_t car,
                                  const CollisionWorld& world, const FPSConfig& config, std::size_t seat = 0);
class VehiclePlayer {
public:
    std::optional<std::size_t> car() const { return car_; }
    bool occupied() const { return car_.has_value(); }
    bool driving() const { return occupied() && seat_ == 0; }
    std::size_t seat() const { return seat_; }
    bool thirdPerson() const { return thirdPerson_; }
    // Only first-person occupants use the cabin waterline instead of the lake.
    std::optional<float> cameraWaterDepth(const VehicleLayer& cars) const;
    std::string exitPrompt(const VehicleLayer& cars) const;
    bool toggle(VehicleLayer& cars, CameraRig& rig, const CollisionWorld& world);
    bool toggleThirdPerson(const VehicleLayer& cars, Camera& camera, const CollisionWorld& world);
    void updateCamera(const VehicleLayer& cars, Camera& camera, const CollisionWorld& world);
    void updateLean(float dt, float requested, const VehicleLayer& cars, Camera& camera, const CollisionWorld& world);
    void setLean(float lean) { lean_ = lean; }
    float lean() const { return lean_; }
    glm::vec3 eyePosition(const VehicleLayer& cars) const; // Occupied seat, independent of camera mode.
    // Shots originate at the occupant, even when a chase camera aims at cover.
    // targetDistance is a displayed actor hit in meters along the view ray.
    Camera firingCamera(const VehicleLayer& cars, const Camera& view, const CollisionWorld& world,
                        float targetDistance = 2048) const;
    // Adopt server-confirmed occupancy; camera mode remains local to this client.
    void followCar(std::optional<std::size_t> car, const VehicleLayer& cars, Camera& camera, std::size_t seat = 0);
private:
    std::optional<std::size_t> car_;
    std::size_t seat_ = 0;
    float lastYaw_ = 0;
    float lean_ = 0, leanYaw_ = -90;
    bool thirdPerson_ = false;
    float firstPersonPitch_ = 0;
};
} // namespace viewer
