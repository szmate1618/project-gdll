#pragma once
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "vehicle_layer.hpp"
#include <limits>
#include <optional>

namespace viewer {
class PlayerInventory;
bool soakCarriedCloth(PlayerInventory& inventory);

// Sample the actor, independently of camera bob and the vehicle chase view.
struct WaterExposure {
    float surfaceAboveEyes = -std::numeric_limits<float>::infinity();
    bool submerged() const { return surfaceAboveEyes > -PlayerWater::mouthBelowEye; }
    bool wetChest() const { return surfaceAboveEyes > -.5f; }
    float meleeSpeed() const { return wetChest() ? .55f : 1.f; }
};

inline WaterExposure waterExposure(const CollisionWorld& world, glm::vec3 eye,
                                   std::optional<std::size_t> vehicle = {}) {
    if (vehicle) {
        const auto* cars = world.vehicles();
        if (!cars || *vehicle >= cars->count()) return {};
        const auto level = vehicleCabinLevel(cars->config(*vehicle),cars->pose(*vehicle));
        return level ? WaterExposure{*level-eye.y} : WaterExposure{};
    }
    const auto surface = world.water().surface(eye.x,eye.z);
    return surface ? WaterExposure{surface->height-eye.y} : WaterExposure{};
}
} // namespace viewer
