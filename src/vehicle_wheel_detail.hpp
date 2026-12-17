#pragma once
#include "model.hpp"
#include <array>

namespace viewer {
// Measured from the four batched tire shells of a prepared LOD0. Coordinates
// are chassis-local meters, with the axle on X and front at negative Z.
struct VehicleWheelFit {
    glm::vec3 center{0};
    float halfWidth = 0, radius = 0, rimFraction = 0;
    glm::vec2 uvCenter{0}, uvUp{0}, uvBack{0};
};
struct VehicleWheelProfile {
    std::array<VehicleWheelFit,4> tires;
    int faceMaterial = -1; // Solid wheels retain their authored metal in the chassis.
    std::vector<Vertex> caps; // Original textured hubcap triangles, if present.
};
bool isVehicleWheelDraw(const DrawInstance& draw);
std::optional<VehicleWheelProfile> vehicleWheelProfile(const Model& nearModel);
std::vector<Primitive> roundedVehicleWheels(const VehicleWheelProfile& profile);
}
