#include "vehicle_powertrain.hpp"
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float rpmPerRad = 60.f / glm::two_pi<float>(), efficiency = .9f;
float approach(float from, float to, float step) { return from + std::clamp(to - from, -step, step); }
float smooth(float value) { const float t = std::clamp(value, 0.f, 1.f); return t * t * (3 - 2 * t); }
}
float vehicleEngineTorque(const VehicleEngineConfig& config, float rpm) {
    const auto& points = config.torqueCurve;
    if (rpm <= points.front().rpm) return points.front().torqueNm;
    for (std::size_t i = 1; i < points.size(); ++i) if (rpm <= points[i].rpm) {
        const float t = (rpm - points[i-1].rpm) / (points[i].rpm - points[i-1].rpm);
        return points[i-1].torqueNm + t * (points[i].torqueNm - points[i-1].torqueNm);
    }
    return points.back().torqueNm;
}
float vehicleGearRatio(const VehicleTransmissionConfig& config, int gear) {
    return (gear < 0 ? config.reverseRatio : config.forwardRatios.at(static_cast<std::size_t>(gear - 1))) * config.finalDrive;
}
VehiclePowertrainOutput advanceVehiclePowertrain(const VehicleConfig& config, VehiclePowertrainState& state,
    float carrierSpin, float throttle, bool brake, float forwardSpeed, float seconds) {
    VehiclePowertrainOutput result{};
    if (!std::isfinite(seconds) || seconds <= 0) return result;
    const auto& engine = config.engine;
    const auto& box = config.transmission;
    if (state.rpm == 0) state.rpm = engine.idleRpm;
    const float pedal = std::clamp(std::abs(throttle), 0.f, 1.f);
    const int selectedGear = state.shiftRemaining > 0 ? state.pendingGear : state.gear;
    const int requestedDirection = throttle == 0 ? (selectedGear < 0 ? -1 : 1) : (throttle < 0 ? -1 : 1);
    const bool reversingDirection = requestedDirection != (state.gear < 0 ? -1 : 1);
    const bool stopped = std::abs(forwardSpeed) <= .5f && std::abs(carrierSpin * config.tireRadius) <= .8f;
    result.brake = brake || (reversingDirection && !stopped);
    if (state.shiftRemaining > 0) {
        state.clutch = 0;
        state.rpm = approach(state.rpm, engine.idleRpm, 5000 * seconds);
        if ((state.pendingGear < 0) != (state.gear < 0)) {
            // Hold a stopped car throughout direction selection. A slope or
            // collision can move it again during the delay: wait for the brakes
            // to stop it before advancing the shift and engaging the new gear.
            result.brake = true;
            if (!stopped) return result;
        }
        state.shiftRemaining = std::max(0.f, state.shiftRemaining - seconds);
        if (state.shiftRemaining > 0) return result;
        state.gear = state.pendingGear;
    }
    // The automatic box selects first at a stop, so pulling away does not wait
    // through several downshifts. A spinning test-stand wheel is not a stop.
    if (state.gear > 1 && std::abs(forwardSpeed) < .5f && std::abs(carrierSpin * config.tireRadius) < .8f)
        state.gear = state.pendingGear = 1;
    const auto shift = [&](int gear) {
        state.pendingGear = gear; state.shiftRemaining = box.shiftSeconds; state.clutch = 0;
    };
    if (result.brake) {
        state.clutch = 0;
        state.rpm = approach(state.rpm, engine.idleRpm, 5000 * seconds);
        return result;
    }
    if (requestedDirection != (state.gear < 0 ? -1 : 1)) {
        shift(requestedDirection < 0 ? -1 : 1);
        result.brake = true;
        return result;
    }
    const int direction = state.gear < 0 ? -1 : 1;
    const float ratio = vehicleGearRatio(box, state.gear);
    const float drivingSpin = -carrierSpin * direction;
    const float coupledRpm = std::max(0.f, drivingSpin * ratio * rpmPerRad);
    const float roadRpm = std::abs(forwardSpeed) * ratio * rpmPerRad / config.tireRadius;
    const float maxRpm = state.gear < 0 ? box.reverseMaxRpm : engine.redlineRpm;
    const float launchRpm = engine.idleRpm + pedal * (engine.launchRpm - engine.idleRpm);
    const float targetRpm = std::clamp(std::max(coupledRpm, launchRpm), engine.idleRpm, maxRpm);
    // The clutch slips for launch/anti-stall. Once coupled, RPM follows wheel
    // speed through the selected ratio; shifts briefly disconnect that link.
    state.rpm = coupledRpm >= launchRpm ? targetRpm : approach(state.rpm, targetRpm, 6000 * seconds);
    const float upshift = engine.idleRpm + (box.upshiftRpm - engine.idleRpm) * (.6f + .4f * pedal);
    if (state.gear > 0) {
        // A spinning unloaded tire must not make the box hunt through gears
        // while the car has barely moved. Require road speed to support the
        // next ratio; downshift decisions likewise follow vehicle progress.
        if (state.gear < static_cast<int>(box.forwardRatios.size()) && coupledRpm >= upshift && roadRpm >= upshift * .8f &&
            roadRpm * box.forwardRatios[state.gear] / box.forwardRatios[state.gear-1] > box.downshiftRpm + 200) {
            shift(state.gear + 1); return result;
        }
        if (state.gear > 1 && roadRpm < box.downshiftRpm && state.rpm < upshift * .85f &&
            roadRpm * box.forwardRatios[state.gear-2] / box.forwardRatios[state.gear-1] < upshift * .85f) {
            shift(state.gear - 1); return result;
        }
    }
    const float engagement = pedal > 0 ? 1.f : smooth((coupledRpm - engine.idleRpm * .7f) / (engine.idleRpm * .3f));
    state.clutch = approach(state.clutch, engagement, seconds / .2f);
    const float positiveTorque = coupledRpm >= maxRpm ? 0 : pedal * vehicleEngineTorque(engine, state.rpm);
    const float engineBraking = (1 - pedal) * engine.engineBrakeNm * std::clamp(coupledRpm / 4000.f, 0.f, 1.5f);
    float torque = (positiveTorque * efficiency - engineBraking / efficiency) * ratio * state.clutch;
    const int drivenCount = config.driveLayout == VehicleDriveLayout::All ? 4 : 2;
    const float wheelInertia = drivenCount * .5f * vehicleWheelMassKg * config.tireRadius * config.tireRadius;
    // Fuel cut near redline and engine braking cannot reverse free-wheel spin
    // in one step. Ground/tire loads may reduce actual acceleration further.
    const float maxDrivingSpin = maxRpm / (ratio * rpmPerRad);
    torque = std::min(torque, std::max(0.f, maxDrivingSpin - drivingSpin) * wheelInertia * .8f / seconds);
    torque = std::max(torque, -std::max(0.f, drivingSpin) * wheelInertia * .8f / seconds);
    result.wheelTorque = -direction * torque;
    return result;
}
glm::vec3 vehicleResistanceForce(const VehicleConfig& config, glm::vec3 velocity, float normalLoad, float seconds) {
    const float speed = glm::length(velocity);
    if (speed < .0001f || seconds <= 0) return {};
    const float drag = .5f * 1.225f * config.dragAreaM2 * speed * speed;
    const float rolling = config.rollingResistance * std::max(0.f, normalLoad);
    const float force = std::min(drag + rolling, config.weightKg * speed / seconds);
    return -velocity * (force / speed);
}
} // namespace viewer
