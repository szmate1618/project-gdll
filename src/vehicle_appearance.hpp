#pragma once
#include <glm/vec4.hpp>
#include <string_view>

namespace viewer {
// Measured on the fitted bodies, in chassis-local metres. Each lens is mirrored
// about centerX. The depth cutoff keeps the projection off the sides and front.
struct VehicleAppearance {
    glm::vec4 windows; // Low and high Y, front and rear Z.
    glm::vec4 headlight, brake, reverse; // Lens center XY and half extents.
    float rearZ, centerX = 0;
};
const VehicleAppearance* vehicleAppearance(std::string_view id);
}
