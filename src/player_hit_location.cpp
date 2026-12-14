#include "player_hit_location.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
using Part = InjuryBodyPart;

const glm::mat4& box(const PlayerBodyPose& body, PlayerBodyPart part) {
    return body.parts[static_cast<std::size_t>(part)];
}

// The long axis of each arm box runs from the proximal to the distal
// joint. The pose already includes the current lift and inward guard turn.
float forearmDistance(const glm::mat4& arm, glm::vec3 contact) {
    const glm::vec3 axis(arm[1]), offset = contact - glm::vec3(arm[3]);
    const float t = glm::dot(offset, axis) / std::max(1e-8f, glm::dot(axis, axis));
    return glm::length(offset - std::clamp(t, -.5f, .5f) * axis);
}
} // namespace

PlayerHitPose playerHitPose(const FPSController& player) {
    const auto state = player.movementState();
    return {state.feet, state.bodyYawDegrees, player.eyeHeight(), player.leanOffset(),
            state.posture, player.config().eyeHeight, player.config().proneLength};
}

InjuryBodyPart guardingForearm(const PlayerBodyPose& body, glm::vec3 contact) {
    const float left = forearmDistance(box(body, PlayerBodyPart::leftLowerArm), contact);
    const float right = forearmDistance(box(body, PlayerBodyPart::rightLowerArm), contact);
    return left <= right ? Part::LeftForearm : Part::RightForearm;
}

InjuryBodyPart playerHitLocation(const PlayerHitPose& player, glm::vec3 contact, const PlayerBodyPose& body) {
    // Work in reference-size meters, X right, Y up, Z forward. The same
    // local landmarks work anywhere on the map, independent of camera pitch.
    const float yaw = glm::radians(player.yawDegrees);
    const glm::vec3 forward(std::cos(yaw), 0, std::sin(yaw));
    const glm::vec3 right(-forward.z, 0, forward.x);
    const float scale = 1.7f / player.standingEyeHeight;
    const auto local = [&](glm::vec3 delta) {
        return glm::vec3(glm::dot(delta, right), delta.y, glm::dot(delta, forward)) * scale;
    };
    const auto point = local(contact - player.feet);
    float nearest = std::numeric_limits<float>::infinity();
    Part result = Part::UpperTorso;
    // Weight squared distance by squared region radius. This keeps the
    // boundary between adjacent regions fixed as the attack radius changes,
    // so the chest doesn't absorb neck hits from larger swept spheres.
    const auto consider = [&](Part part, glm::vec3 center, float radius) {
        const auto offset = point - center;
        const float distance = glm::dot(offset, offset) - radius * radius;
        if (distance < nearest) {
            nearest = distance;
            result = part;
        }
    };

    // The prone controller's anchor stays under the eyes. The back of the
    // torso extends behind it, while hips stay fixed during an upright lean.
    const float crouch = std::min(player.posture, 1.f);
    const float prone = std::max(0.f, player.posture - 1.f);
    const float length = player.proneLength * scale;
    const auto eye = local(player.leanOffset + glm::vec3(0, player.eyeHeight, 0));
    const auto pelvis = glm::mix(glm::vec3(0, .94f - .58f * crouch, -.09f * crouch),
                                 glm::vec3(0, .17f, -.7f * length), prone);
    const auto spine = [&](float t) { return glm::mix(pelvis, eye, t); };
    consider(Part::Head, eye, .115f);
    consider(Part::Neck, spine(.8f), .085f);
    consider(Part::UpperTorso, spine(.55f), .16f);
    consider(Part::LowerTorso, spine(.25f), .125f);
    consider(Part::Pelvis, pelvis, .105f);

    for (bool isRight : {false, true}) {
        const float side = isRight ? 1.f : -1.f;
        const auto hip = pelvis + glm::vec3(.13f * side, 0, 0);
        const auto knee = glm::mix(glm::vec3(.12f * side, .5f - .25f * crouch, .03f + .18f * crouch),
                                   glm::vec3(.16f * side, .10f, -.7f * length - .41f), prone);
        const auto ankle = glm::vec3(.12f * side, .12f, -prone * (.7f * length + .82f));
        const auto foot = ankle + glm::vec3(0, -.075f, .08f - .19f * prone);
        consider(isRight ? Part::RightHip : Part::LeftHip, hip, .085f);
        consider(isRight ? Part::RightUpperLeg : Part::LeftUpperLeg, (hip + knee) * .5f, .095f);
        consider(isRight ? Part::RightKnee : Part::LeftKnee, knee, .08f);
        consider(isRight ? Part::RightLowerLeg : Part::LeftLowerLeg, (knee + ankle) * .5f, .07f);
        consider(isRight ? Part::RightAnkle : Part::LeftAnkle, ankle, .055f);
        consider(isRight ? Part::RightFoot : Part::LeftFoot, foot, .06f);

        // Use the solved arms when available. Other actions have no server
        // arm rig, so use relaxed arms transitioning to supported crawling.
        auto shoulder = spine(.70f) + glm::vec3(.22f * side, 0, 0);
        auto elbow = shoulder + glm::mix(glm::vec3(.035f * side, -.30f, 0),
                                          glm::vec3(.055f * side, -.17f, -.16f), prone);
        auto wrist = elbow + glm::mix(glm::vec3(0, -.25f, .09f), glm::vec3(0, -.04f, .27f), prone);
        auto hand = wrist + glm::vec3(0, -.08f * (1 - prone), .06f);
        if (body.enabled && prone == 0) {
            const auto& upper = box(body, isRight ? PlayerBodyPart::rightUpperArm : PlayerBodyPart::leftUpperArm);
            const auto& lower = box(body, isRight ? PlayerBodyPart::rightLowerArm : PlayerBodyPart::leftLowerArm);
            const auto& fist = box(body, isRight ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist);
            shoulder = local(glm::vec3(upper[3]) - player.feet - .5f * glm::vec3(upper[1]));
            elbow = local(glm::vec3(lower[3]) - player.feet - .5f * glm::vec3(lower[1]));
            wrist = local(glm::vec3(lower[3]) - player.feet + .5f * glm::vec3(lower[1]));
            hand = local(glm::vec3(fist[3]) - player.feet);
        }
        consider(isRight ? Part::RightShoulder : Part::LeftShoulder, shoulder, .08f);
        consider(isRight ? Part::RightUpperArm : Part::LeftUpperArm, (shoulder + elbow) * .5f, .06f);
        consider(isRight ? Part::RightElbow : Part::LeftElbow, elbow, .055f);
        consider(isRight ? Part::RightForearm : Part::LeftForearm, (elbow + wrist) * .5f, .055f);
        consider(isRight ? Part::RightWrist : Part::LeftWrist, wrist, .045f);
        consider(isRight ? Part::RightHand : Part::LeftHand, hand, .06f);
    }
    return result;
}
} // namespace viewer
