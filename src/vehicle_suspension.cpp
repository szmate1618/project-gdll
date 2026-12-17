#include "vehicle_suspension.hpp"
#include <glm/gtc/constants.hpp>
#include <cmath>

namespace viewer {
namespace {
float sprungMass(const VehicleConfig& config, std::size_t wheel) {
    const float fraction = wheel < 2 ? config.suspension.frontWeightFraction : 1 - config.suspension.frontWeightFraction;
    return (config.weightKg - 4 * config.wheelMassKg) * fraction * .5f;
}
}
glm::vec3 vehicleChassisCenterOfMass(const VehicleConfig& config) {
    const auto front = (config.wheels[0] + config.wheels[1]) * .5f;
    const auto rear = (config.wheels[2] + config.wheels[3]) * .5f;
    auto center = front * config.suspension.frontWeightFraction + rear * (1 - config.suspension.frontWeightFraction);
    center.y = config.suspension.centerOfMassHeight - vehiclePivotHeight;
    return center;
}
float vehicleWheelSupportMass(const VehicleConfig& config, std::size_t wheel) {
    return sprungMass(config, wheel) + config.wheelMassKg;
}
void configureVehicleSuspension(b3WheelJointDef& joint, const VehicleConfig& config,
                               const b3MassData& chassis, std::size_t wheel, float gravity, float attachedMass) {
    const auto& s = config.suspension;
    const float frequency = wheel < 2 ? s.frontFrequencyHz : s.rearFrequencyHz;
    const float damping = wheel < 2 ? s.frontDampingRatio : s.rearDampingRatio;
    const float omega = glm::two_pi<float>() * frequency;
    const float mass = sprungMass(config, wheel);
    const float preload = gravity / (omega * omega);
    auto anchor = config.wheels[wheel];
    anchor.y -= preload;
    joint.base.localFrameA.p = {anchor.x, anchor.y, anchor.z};

    const auto lever = glm::cross(anchor - glm::vec3(chassis.center.x, chassis.center.y, chassis.center.z), glm::vec3(0, 1, 0));
    const auto& i = chassis.inertia;
    const glm::mat3 inertia({i.cx.x, i.cx.y, i.cx.z}, {i.cy.x, i.cy.y, i.cy.z}, {i.cz.x, i.cz.y, i.cz.z});
    const float inverseMass = 1 / chassis.mass + 1 / attachedMass + glm::dot(lever, glm::inverse(inertia) * lever);
    // Box3D derives stiffness/damping from the two-body joint effective mass.
    // Convert body ride settings so k=m_sprung*omega^2 and c=2*zeta*m_sprung*omega.
    const float massRatio = std::sqrt(mass * inverseMass);
    joint.enableSuspensionSpring = true;
    joint.suspensionHertz = frequency * massRatio;
    joint.suspensionDampingRatio = damping * massRatio;
    joint.enableSuspensionLimit = true;
    joint.lowerSuspensionLimit = preload - s.droopTravel;
    joint.upperSuspensionLimit = preload + s.compressionTravel;
}
} // namespace viewer
