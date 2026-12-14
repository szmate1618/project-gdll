#include "player_injury_animation.hpp"
#include "player_injury_movement.hpp"

#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
glm::vec2 playerLegInjury(const PlayerInjuryMovement& movement) {
    // A push to the right loads the left leg. Recover the two independent
    // severities from the movement checkpoint, before stamina is applied.
    return 2.f * (glm::vec2(1) - glm::vec2(movement.rightAcceleration, movement.leftAcceleration));
}

PlayerLimp playerLimp(glm::vec2 injury, float stridePhase, float speed, float posture) {
    if (injury == glm::vec2(0)) return {};
    const float walking = glm::smoothstep(.08f, .85f, speed);
    const float upright = 1.f - glm::smoothstep(.4f, 1.4f, posture);
    // Left touchdown is phase zero, right is one half. Yield just after
    // loading the sore leg, then carry the weight over the better leg.
    const float support = std::cos(glm::two_pi<float>() * (stridePhase - .12f));
    const float load = walking * upright *
        (injury.x * std::max(0.f, support) + injury.y * std::max(0.f, -support));
    const float bias = upright * (injury.x - injury.y);
    const float transfer = bias * (.52f + .48f * walking) - .42f * walking * support * std::abs(bias);
    return {.037f * transfer, .055f * load * std::abs(support), .087f * transfer};
}

float armLowering(const PlayerBodyPose& pose, int hand) {
    // The effort to raise a hurt arm is visible in the wind-up. At the
    // blocking threshold both forearms must agree with the hit test.
    return pose.armInjury[hand] * (1.f - glm::smoothstep(0.f, .8f, pose.guard));
}

PlayerBodyPose displayArms(const PlayerBodyPose& pose) {
    if (!pose.enabled || (pose.armInjury == glm::vec2(0) && pose.guardBreak == 0)) return pose;
    auto result = pose;
    const auto& chest = pose.parts[std::size_t(PlayerBodyPart::upperTorso)];
    const auto right = glm::normalize(glm::vec3(chest[0]));
    const auto back = glm::normalize(glm::vec3(chest[2]));
    for (int i = 0; i < 2; ++i) {
        const auto upper = std::size_t(i ? PlayerBodyPart::rightUpperArm : PlayerBodyPart::leftUpperArm);
        const auto& arm = pose.parts[upper];
        const auto shoulder = glm::vec3(arm[3]) - .5f * glm::vec3(arm[1]);
        const auto elbow = shoulder + glm::vec3(arm[1]);
        float drop = armLowering(pose, i);
        if ((pose.striking | pose.returning) & (1u << i)) {
            // Ease to the solved hand as soon as the folded arm opens.
            const auto reach = glm::distance(shoulder, glm::vec3(pose.parts[upper + 2][3]));
            drop *= 1.f - glm::smoothstep(.08f, .21f, reach);
        }
        const float spread = (i ? -1.f : 1.f) * pose.guardBreak;
        if (drop == 0 && spread == 0) continue;
        // Rotate the forearm and fist together about the elbow, then let
        // the raised upper arm fall back about its fixed shoulder.
        const auto around = [](glm::vec3 pivot, float angle, glm::vec3 axis) {
            const auto rotation = glm::rotate(glm::mat4(1), angle, axis);
            return glm::translate(glm::mat4(1), pivot) * glm::translate(rotation, -pivot);
        };
        const auto lower = around(elbow, .87f * spread, back) *
                           around(elbow, -.82f * drop - .40f * pose.guardBreak, right);
        const auto fall = around(shoulder, -.47f * pose.guard * pose.guardBreak, right);
        result.parts[upper] = fall * arm;
        for (auto part : {upper + 1, upper + 2}) result.parts[part] = fall * lower * pose.parts[part];
    }
    return result;
}
} // namespace viewer
