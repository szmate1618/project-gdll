#include "player_rig.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
PlayerPalette seatedPlayerSkinMatrices(PlayerUpperBody body, float footwellDepth, bool driver, float steering) {
    using glm::vec3;
    // Work about the authored eye socket. The pelvis rests slightly behind
    // it and the upper spine inclines forward to bring the face over it.
    PlayerLocomotionPose pose;
    pose.pelvisYaw = pose.torsoYaw = -90;
    pose.pelvis = {0, -.805f, .105f};
    pose.gait.chest = glm::angleAxis(glm::radians(7.f), vec3(1, 0, 0));
    pose.gait.head = glm::inverse(pose.gait.chest);
    // Scale road-wheel deflection to a comfortable two-handed range.
    const float turn = std::clamp(steering * 1.65f, -.9f, .9f);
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
        const float drop = std::clamp(footwellDepth + leg.knee.y - .095f, .14f, driver ? .379f : .418f);
        leg.ankle = leg.knee + vec3(0, -drop, -std::sqrt(length*length - drop*drop));
        leg.foot.yawDegrees = -90.f + 7.f * side;
        leg.foot.normal = glm::normalize(vec3(0, 1, driver ? .31f : .08f));

        // Vehicle files supply the eye position but no steering wheel socket.
        // Tilt the nominal rim away at the top. Passengers rest their hands
        // above their thighs even as they look around or lean to the side.
        auto& target = body.targets[i];
        if (driver) {
            const vec3 radial{std::cos(turn), .96f * std::sin(turn), -.28f * std::sin(turn)};
            target.palm = vec3(0, -.31f, -.425f) + side * .175f * radial;
        } else {
            target.palm = leg.knee + vec3(-side * .024f, .12f, .055f);
        }
        target.elbow = {side * .278f, driver ? -.49f : -.54f, -.005f};
        target.weight = 1;
    }
    return playerSkinMatrices(pose, body);
}
} // namespace viewer
