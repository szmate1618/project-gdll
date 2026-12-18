#include "vehicle_damage.hpp"
#include "vehicle_config.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
bool VehicleDamage::wrecked() const {
    // Both front corners gone, or three crushed panels anywhere.
    if ((bits & 15) == 15) return true;
    // Retain the low bit of each 11 pair. Clear the first two set bits
    // and check whether any remain.
    unsigned crushed = bits & (bits >> 1) & 0x5555u;
    crushed &= crushed - 1;
    crushed &= crushed - 1;
    return crushed != 0;
}

void VehicleDamage::impact(const VehicleConfig& car, glm::vec3 local, float speed, float otherKg) {
    if (!std::isfinite(speed) || !std::isfinite(otherKg) || otherKg < 0 ||
        !std::isfinite(local.x) || !std::isfinite(local.z)) return;
    // Reduced-mass energy expressed as a speed against a wall. Hitting a
    // light movable prop costs much less than hitting a rigid building.
    if (otherKg > 0) speed *= std::sqrt(otherKg / (car.weightKg + otherKg));
    const float kmh = speed * 3.6f;
    if (kmh < 8) return;
    const unsigned grade = kmh < 25 ? 1 : kmh < 50 ? 2 : 3;
    const float x = 2 * local.x / car.bodyWidth.value_or(car.dimensions.x);
    const float z = 2 * local.z / car.dimensions.z;
    const unsigned side = x > 0 ? 1 : 0;
    const bool end = std::abs(z) >= .64f;
    const unsigned bumper = (z < 0 ? FrontLeft : RearLeft) + side;
    const unsigned door = (z < 0 ? LeftFrontDoor : LeftRearDoor) + side;
    const unsigned zone = end ? bumper : door;
    const unsigned neighbor = end ? (bumper ^ 1u) : (z < 0 ? LeftRearDoor : LeftFrontDoor) + side;
    // Each solve can report the same contact on several hulls. Retain the
    // strongest blow, independent of event ordering or time spent touching.
    const auto raise = [&](unsigned panel, unsigned value) {
        if (value > level(panel)) {
            const unsigned shift = 2 * panel;
            bits = static_cast<std::uint16_t>((bits & ~(3u << shift)) | (value << shift));
        }
    };
    raise(zone, grade);
    if (kmh >= 80) {
        raise(neighbor, 3);
        raise(end ? door : bumper, 3);
    } else if (std::abs(end ? x : z) < (end ? .25f : .12f)) {
        raise(neighbor, grade);
    } else if (grade == 3) {
        raise(end ? door : bumper, 1);
    }
}

VehicleDamageEffects vehicleDamageEffects(VehicleDamage damage) {
    VehicleDamageEffects result;
    if (!damage.bits) return result;
    const bool wreck = damage.wrecked();
    if (wreck) result.power = 0;
    else if (damage.leaking()) result.power = .52f;
    else if (damage.level(VehicleDamage::FrontLeft) == 2 || damage.level(VehicleDamage::FrontRight) == 2)
        result.power = .82f;
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned corner = i < 2 ? i : i + 4;
        if (damage.level(corner) == 3 || damage.level(i+2) == 3) result.grip[i] = .62f;
    }
    // A small pull toward the damaged front wheel. Full steering remains available.
    if (!wreck) result.steeringBias = (result.grip[0] - result.grip[1]) * .14f;
    return result;
}
} // namespace viewer
