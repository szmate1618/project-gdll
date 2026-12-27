#pragma once

#include "model.hpp"

namespace viewer {
struct VehicleConfig;
struct RollingWheels;

// Linear RGBA stores dust, oxide, exposed metal and panel light. The texture
// spans the side and half of each bumper, from the ground to the roof.
struct VehicleFinishMask {
    ImageData image;
    glm::vec4 mapping; // Chassis (Z,Y) in metres to UV scale and offset.
};

VehicleFinishMask bakeVehicleFinish(const VehicleConfig& car, const RollingWheels* wheels);
}
