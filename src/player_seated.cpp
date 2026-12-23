#include "player_seated.hpp"
#include "player_lean.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_access.hpp"

#include <json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace viewer {
PlayerSeatFits loadPlayerSeatFits(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {}; // Custom clip sets can use the generic seat.
    try {
        std::ifstream input(path);
        const auto data = nlohmann::json::parse(input);
        if (!data.is_object()) throw std::runtime_error("Expected seat fits by vehicle ID");
        PlayerSeatFits fits;
        for (const auto& [id, row] : data.items()) {
            const auto& center = row.at("wheelCenter");
            if (!center.is_array() || center.size() != 3) throw std::runtime_error("Invalid wheel center for " + id);
            PlayerSeatFit fit{row.at("floorDepth").get<float>(),
                              {center[0].get<float>(), center[1].get<float>(), center[2].get<float>()},
                              row.at("wheelRadius").get<float>(), row.at("tiltDegrees").get<float>()};
            fit.ankleReach = row.value("ankleReach", fit.ankleReach);
            // A seated rig has fixed leg and arm lengths. Reject placements
            // outside the available footwell and dashboard space.
            if (id.empty() || fit.floorDepth < .88f || fit.floorDepth > 1.21f ||
                fit.ankleReach < .42f || fit.ankleReach > .64f ||
                std::abs(fit.wheelCenter.x) > .1f || fit.wheelCenter.y < -.5f || fit.wheelCenter.y > -.15f ||
                fit.wheelCenter.z < -.55f || fit.wheelCenter.z > -.25f ||
                fit.wheelRadius < .12f || fit.wheelRadius > .23f || fit.tiltDegrees < 0 || fit.tiltDegrees > 50)
                throw std::runtime_error("Invalid player seat fit for " + id);
            fits.emplace(id, fit);
        }
        return fits;
    } catch (const std::exception& e) {
        throw std::runtime_error(path.string() + ": " + e.what());
    }
}

PlayerPalette seatedPlayerSkinMatrices(PlayerUpperBody body, const PlayerSeatFit& fit, bool driver, float steering) {
    using glm::vec3;
    // The face is already 10 cm ahead of the spine in the bind pose.
    // Allow a slight recline and keep the eye socket over the seat eye.
    PlayerLocomotionPose pose;
    pose.pelvisYaw = pose.torsoYaw = -90;
    pose.pelvis = {0, -.805f, .085f};
    pose.gait.chest = glm::angleAxis(glm::radians(-1.65f), vec3(1, 0, 0));
    pose.gait.head = glm::inverse(pose.gait.chest);
    if (driver) {
        // Keep the shoulders square to the wheel. The clavicles and
        // spine can still help the high hand at full lock and lean.
        body.torsoFollow = 0;
        pose.reachBalance = 1;
        for (auto& limb : pose.gait.sides)
            limb.arm = glm::angleAxis(glm::radians(-55.f), vec3(1, 0, 0));
    }
    const auto rim = fit.wheelOrientation(steering);
    const auto radial = rim * vec3(1, 0, 0);
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        auto& leg = pose.legs[i];
        leg.hip = pose.pelvis + vec3(side * .095f, 0, 0);
        // Bring the knees up in shallow footwells to keep the feet below
        // the dashboard. Keep both 43 cm links of the walking rig.
        const float reach = std::min(1.63f-fit.floorDepth, fit.ankleReach);
        leg.ankle = {side * .115f, .095f-fit.floorDepth, -reach};
        const auto span = leg.ankle-leg.hip;
        const auto bend = glm::normalize(glm::cross(span,vec3(-1,0,0)));
        constexpr float length = .43f;
        leg.knee = leg.hip + .5f*span + bend*std::sqrt(length*length-.25f*glm::dot(span,span));
        leg.foot.yawDegrees = -90.f + 4.f * side;
        leg.foot.normal = glm::normalize(vec3(0, 1, driver ? .31f : .08f));

        // Keep both palms on opposite sides of the rim as it turns.
        // Passengers rest their hands face down above their thighs.
        auto& target = body.targets[i];
        const auto strike = target;
        vec3 fingers, inward;
        if (driver) {
            // The authored radius ends at the centreline. Let the inner
            // surface of the rigid palm touch the outer edge of the rim.
            constexpr float palmThickness = .025f;
            target.palm = fit.wheelCenter + side * (fit.wheelRadius + fit.gripRadius + palmThickness) * radial;
            fingers = rim * vec3(0, 0, -1);
            inward = -side * radial;
        } else {
            target.palm = leg.knee + vec3(-side * .024f, .12f, .055f);
            fingers = {0, 0, -1};
            inward = {0, -1, 0};
        }
        target.orientation = glm::quat_cast(glm::mat3(glm::cross(fingers, inward), fingers, inward));
        target.elbow = {side * .278f, driver ? -.49f : -.54f, -.005f};
        if (strike.weight > 0) {
            target.palm = glm::mix(target.palm,strike.palm,strike.weight);
            target.elbow = glm::mix(target.elbow,strike.elbow,strike.weight);
            target.orientation.reset();
        }
        target.weight = 1;
    }
    return playerSkinMatrices(pose, body);
}

PlayerPalette vehiclePlayerSkinMatrices(const VehiclePose& car, glm::vec3 eye, const PlayerSeatFit& fit,
                                        bool driver, glm::vec3 viewDirection, float lean, const VehicleStrike* strike) {
    const auto& chassis = car.chassis;
    const auto direction = glm::inverse(chassis.rotation) * viewDirection;
    PlayerUpperBody body;
    if (strike) {
        const auto contact = strike->localHit-eye;
        const float t = strike->progress;
        const float amount = glm::smoothstep(.06f,VehicleStrike::contact,t) *
            (1-glm::smoothstep(VehicleStrike::contact,1.f,t));
        const int hand = contact.x < 0 ? 0 : 1;
        const float side = hand ? 1.f : -1.f;
        auto& target = body.targets[hand];
        target.weight = body.punchReach = amount;
        body.punchTurn = side*amount;
        target.palm = contact*.94f;
        target.elbow = glm::vec3(.30f*side,-.30f,.02f)+.28f*contact;
    }
    body.yawOffset = glm::degrees(std::atan2(direction.x, -direction.z));
    body.pitch = glm::degrees(std::asin(std::clamp(direction.y, -1.f, 1.f)));
    if (driver) {
        // The seat back limits neck extension. Only the visible pose is
        // constrained here, so aiming and looking around retain full travel.
        constexpr float turn = 55.f;
        body.yawOffset = std::clamp(body.yawOffset, -turn, turn);
        body.pitch = std::clamp(body.pitch, -25.f, 12.f);
        // The left shoulder runs out of room at the door. As the driver
        // turns toward it, leave space for the head beside the side glass.
        const float towardDoor = glm::smoothstep(0.f, turn, -body.yawOffset);
        lean *= lean < 0 ? glm::mix(.24f, .08f, towardDoor) : .4f;
    }
    body.lean = playerLeanTransform({}, 1.7f, driver ? -90.f : body.yawOffset - 90.f, lean);
    auto world = glm::mat4_cast(chassis.rotation);
    const float steering = driver ? frontAxleSteering(glm::mat3(world),car.wheels) : 0;
    auto palette = seatedPlayerSkinMatrices(body,fit,driver,steering);
    world[3] = {chassis.center + chassis.rotation * eye, 1};
    for (std::size_t i = 1; i < palette.size(); ++i) palette[i] = world * palette[i];
    return palette;
}
} // namespace viewer
