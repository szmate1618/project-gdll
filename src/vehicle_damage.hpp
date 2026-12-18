#pragma once
#include <glm/vec3.hpp>
#include <cstdint>

namespace viewer {
struct VehicleConfig;

// Two bits per panel, in the same order as the vehicle vertex shader.
// Even numbers are on the driver's left when facing local -Z.
struct VehicleDamage {
    enum Zone : unsigned { FrontLeft, FrontRight, LeftFrontDoor, RightFrontDoor,
                           LeftRearDoor, RightRearDoor, RearLeft, RearRight };
    std::uint16_t bits = 0;
    unsigned level(unsigned zone) const { return (bits >> (2 * zone)) & 3u; }
    bool wrecked() const;
    bool leaking() const { return level(FrontLeft) == 3 || level(FrontRight) == 3; }
    // Chassis-local metres. Speed is the closing speed along the contact
    // normal (m/s). Zero opposing mass means a fixed obstacle.
    void impact(const VehicleConfig& car, glm::vec3 local, float speed, float otherKg = 0);
};
static_assert(sizeof(VehicleDamage) == 2);

struct VehicleDamageEffects {
    float power = 1, steeringBias = 0;
    float grip[4]{1,1,1,1}; // FL, FR, RL, RR
};
VehicleDamageEffects vehicleDamageEffects(VehicleDamage damage);
} // namespace viewer
