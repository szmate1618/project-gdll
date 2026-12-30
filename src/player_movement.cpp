#include "fps_controller.hpp"
#include "swing_movement.hpp"
#include "player_equipment_load.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
// A forward walk transitions to a run in 0.3125 s at base strength.
float walkingAcceleration(const FPSConfig& config) {
    return (config.runSpeed - config.walkSpeed) / .3125f;
}
} // namespace

float FPSController::baseMovementSpeed(bool run, float forward, float right) const {
    const auto movingStance = grounded_ ? stance_ : takeoffStance_;
    if (movingStance == PlayerStance::Prone) return config_.proneSpeed;
    if (movingStance == PlayerStance::Crouched || traversal_.sideways) return config_.crouchSpeed;
    if (!run) return config_.walkSpeed;
    const float longitudinal = forward < 0 ? (config_.runSpeed + config_.walkSpeed) * .5f : config_.runSpeed;
    const float sideways = (3 * config_.runSpeed + config_.walkSpeed) * .25f;
    const float weight = std::abs(forward) + std::abs(right);
    return weight > 0 ? (std::abs(forward) * longitudinal + std::abs(right) * sideways) / weight : 0;
}

float FPSController::movementSpeed(bool run, float forward, float right) const {
    const auto movingStance = grounded_ ? stance_ : takeoffStance_;
    const float stamina = run && movingStance == PlayerStance::Standing ? exertion_.speedMultiplier() : 1;
    const float penalty = movingStance == PlayerStance::Standing ?
        playerEquipmentPenalties(equipmentMassKg_, attributes_.lowerBodyMuscleMass()).movement : 0;
    const float multiplier = std::max(0.f, std::min(stamina, injuryMovement_.speed) - penalty);
    return baseMovementSpeed(run, forward, right) * attributes_.movementSpeedMultiplier() * multiplier;
}

void FPSController::updateHorizontalMovement(float dt, const FPSInput& input, float wading,
                                             glm::vec2 current, std::optional<glm::vec3> deck) {
    // Steering, effort and swing braking act only on the rider's own motion.
    const auto walking = steer(horizontalVelocity_ - vehicleCarry_, dt, input, wading, current);
    if (grounded_ && (deck || vehicleCarry_ != glm::vec2(0))) {
        // Match gentle changes exactly. Brake or turn harder than the grip
        // allows and the rider slides. A road landing sheds the remaining
        // speed at the ordinary braking rate without turning it into steps.
        constexpr float grip = .6f;
        const float acceleration = deck ? grip * config_.gravity : 2 * walkingAcceleration(config_);
        const auto target = deck ? glm::vec2(deck->x, deck->z) : glm::vec2(0);
        const auto slip = target - vehicleCarry_;
        const float speed = glm::length(slip);
        const float limit = acceleration * dt;
        vehicleCarry_ = speed <= limit ? target : vehicleCarry_ + slip * (limit / speed);
    }
    horizontalVelocity_ = vehicleCarry_ + walking;
}

glm::vec2 FPSController::steer(glm::vec2 motion, float dt, const FPSInput& input, float wading, glm::vec2 current) {
    const float yaw = glm::radians(input.yawDegrees);
    const glm::vec2 forward(std::cos(yaw), std::sin(yaw));
    const glm::vec2 right(-forward.y, forward.x);
    glm::vec2 target(input.forward, input.right);
    const float length = glm::length(target);
    if (length > 1) target /= length;
    // Charge intent changes once, weighted by current speed. Holding a target
    // during acceleration must not charge the same velocity error every tick.
    const float intentLength = glm::length(target);
    const glm::vec2 intent = intentLength > 0 ? (forward * target.x + right * target.y) / intentLength : glm::vec2(0);
    const float speed = glm::length(motion);
    if (intentLength > 0 && speed > 0) {
        const float turn = std::min(glm::length(intent - movementIntent_),
            glm::length(intent - motion / speed));
        exertion_.load += config_.exertion.directionLoad * turn *
            std::min(1.f, speed / (config_.runSpeed * attributes_.movementSpeedMultiplier()));
    }
    movementIntent_ = intent;
    const float swingScale = std::isfinite(input.swingMovementScale) ?
        std::clamp(input.swingMovementScale, 0.f, 1.f) : 1.f;
    // Footing holds a stationary wader in place. Walking upstream costs
    // more of the available speed than moving with the same current.
    const float resistance = wading * (.68f - .22f * glm::dot(intent, current));
    const float targetSpeed = movementSpeed(input.run, input.forward, input.right) * swingScale * (1 - resistance);
    target *= targetSpeed;
    const float equipmentPenalty = playerEquipmentPenalties(equipmentMassKg_, attributes_.lowerBodyMuscleMass()).movement;

    // An active swing sheds excess speed radially before ordinary steering.
    // Muscle mass scales its braking; injuries and stamina do not alter it.
    if (swingScale < 1 && speed > targetSpeed) {
        const float swingBraking = swingDecelerationMetresPerSecondSquared * attributes_.lowerBodyMuscleMass() *
            (1 - equipmentPenalty);
        if (swingBraking <= 0) return motion;
        const float brakingSeconds = std::min(dt, (speed - targetSpeed) / swingBraking);
        const float reducedSpeed = std::max(targetSpeed,
            speed - swingBraking * brakingSeconds);
        motion *= reducedSpeed / speed;
        dt -= brakingSeconds;
        if (dt <= 0) return motion;
    }

    // Project world momentum onto the current input axes; looking around must
    // not rotate the existing velocity with the camera.
    const glm::vec2 velocity(glm::dot(motion, forward), glm::dot(motion, right));
    const glm::vec2 delta = target - velocity;
    const float baseAcceleration = walkingAcceleration(config_) * attributes_.lowerBodyMuscleMass();
    // Lateral force uses the opposite leg, including when braking or reversing.
    const glm::vec2 injuryAcceleration(injuryMovement_.forwardAcceleration,
        delta.y < 0 ? injuryMovement_.leftAcceleration : injuryMovement_.rightAcceleration);
    const glm::vec2 acceleration = baseAcceleration * glm::max(glm::vec2(0),
        glm::min(injuryAcceleration, glm::vec2(exertion_.accelerationMultiplier())) - glm::vec2(equipmentPenalty));
    glm::vec2 brakingTime(0), effort(0);
    for (int axis = 0; axis < 2; ++axis) {
        if (acceleration[axis] <= 0) continue;
        const float distance = std::abs(delta[axis]);
        const float brakingDistance = velocity[axis] * delta[axis] < 0 ?
            std::min(std::abs(velocity[axis]), distance) : 0;
        brakingTime[axis] = brakingDistance / (2 * acceleration[axis]);
        // Effort is seconds at full axis strength, with reversal split at zero.
        effort[axis] = std::min(dt, brakingTime[axis] + (distance - brakingDistance) / acceleration[axis]);
    }
    const float totalEffort = glm::length(effort);
    if (totalEffort > dt) effort *= dt / totalEffort;
    glm::vec2 change(0);
    for (int axis = 0; axis < 2; ++axis) {
        // Braking consumes its share at 2a, then any remaining share uses a.
        const float travel = acceleration[axis] * (effort[axis] + std::min(effort[axis], brakingTime[axis]));
        change[axis] = std::copysign(std::min(travel, std::abs(delta[axis])), delta[axis]);
    }
    if (change == delta) return forward * target.x + right * target.y;
    return motion + (forward * change.x + right * change.y);
}

} // namespace viewer
