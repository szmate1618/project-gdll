#include "player_seated.hpp"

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
            // A seated rig has fixed leg and arm lengths. Reject placements
            // outside the available footwell and dashboard space.
            if (id.empty() || fit.floorDepth < 1.f || fit.floorDepth > 1.21f ||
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
    // Work about the authored eye socket. The pelvis rests slightly behind
    // it and the upper spine inclines forward to bring the face over it.
    PlayerLocomotionPose pose;
    pose.pelvisYaw = pose.torsoYaw = -90;
    pose.pelvis = {0, -.805f, .105f};
    pose.gait.chest = glm::angleAxis(glm::radians(7.f), vec3(1, 0, 0));
    pose.gait.head = glm::inverse(pose.gait.chest);
    // Let the head lead a driver's glance. Keep the shoulders forward so
    // the outside hand can still reach the top of a turned wheel.
    if (driver) {
        body.torsoFollow = .25f;
        for (auto& limb : pose.gait.sides)
            limb.arm = glm::angleAxis(glm::radians(-55.f), vec3(1, 0, 0));
    }
    // Scale road-wheel deflection to a comfortable two-handed range.
    const float turn = std::clamp(steering * 1.65f, -.9f, .9f);
    const auto rim = glm::angleAxis(-glm::radians(fit.tiltDegrees), vec3(1, 0, 0)) *
                     glm::angleAxis(turn, vec3(0, 0, 1));
    const auto radial = rim * vec3(1, 0, 0);
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        auto& leg = pose.legs[i];
        leg.hip = pose.pelvis + vec3(side * .095f, 0, 0);
        const float rise = driver ? .069f : .042f;
        // Fit a shallow footwell by bringing the feet forward, keeping
        // the same 43 cm links as the walking rig.
        constexpr float length = .43f;
        const vec3 thigh{side * .055f, rise, -std::sqrt(length*length - rise*rise - .055f*.055f)};
        leg.knee = leg.hip + thigh;
        const float drop = std::clamp(fit.floorDepth + leg.knee.y - .095f, .14f, driver ? .379f : .418f);
        leg.ankle = leg.knee + vec3(0, -drop, -std::sqrt(length*length - drop*drop));
        leg.foot.yawDegrees = -90.f + 7.f * side;
        leg.foot.normal = glm::normalize(vec3(0, 1, driver ? .31f : .08f));

        // Keep both palms on opposite sides of the rim as it turns.
        // Passengers rest their hands face down above their thighs.
        auto& target = body.targets[i];
        vec3 fingers, inward;
        if (driver) {
            // The authored radius ends at the centreline. Let the inner
            // surface of the rigid palm touch the outer edge of the rim.
            constexpr float rimThickness = .015f, palmThickness = .025f; // Half-widths in metres.
            target.palm = fit.wheelCenter + side * (fit.wheelRadius + rimThickness + palmThickness) * radial;
            fingers = rim * vec3(0, 0, -1);
            inward = -side * radial;
        } else {
            target.palm = leg.knee + vec3(-side * .024f, .12f, .055f);
            fingers = {0, 0, -1};
            inward = {0, -1, 0};
        }
        target.orientation = glm::quat_cast(glm::mat3(glm::cross(fingers, inward), fingers, inward));
        target.elbow = {side * .278f, driver ? -.49f : -.54f, -.005f};
        target.weight = 1;
    }
    return playerSkinMatrices(pose, body);
}
} // namespace viewer
