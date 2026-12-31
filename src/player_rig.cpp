#include "player_rig.hpp"
#include "player_body_ik.hpp"
#include "player_fists.hpp"
#include "player_injury_animation.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
using glm::vec3;
using glm::mat3;
using glm::mat4;
constexpr vec3 up{0, 1, 0}, front{0, 0, 1}, left{1, 0, 0};
glm::quat yaw(float degrees) { return glm::angleAxis(glm::radians(-degrees), up); }
glm::quat pitch(float degrees) { return glm::angleAxis(glm::radians(-degrees), left); }

mat3 frame(vec3 y, vec3 z) {
    y = glm::normalize(y);
    auto x = glm::cross(y, z);
    if (glm::dot(x, x) < 1e-8f) x = glm::cross(y, std::abs(y.y) < .9f ? up : front);
    x = glm::normalize(x);
    return {x, y, glm::cross(x, y)};
}
mat4 place(vec3 source, vec3 target, mat3 rotation) {
    mat4 result(rotation);
    result[3] = {target - rotation * source, 1};
    return result;
}
vec3 joint(const mat4& matrix, vec3 position) {
    return vec3(matrix * glm::vec4(position, 1));
}
mat4 segment(vec3 a, vec3 b, vec3 start, vec3 end, vec3 lateral) {
    // Keep roll stable when a forearm swings through horizontal.
    auto basis = frame(start - end, glm::cross(lateral, start - end));
    basis[1] *= glm::distance(start, end) / glm::distance(a, b);
    return place(a, start, basis * glm::transpose(frame(a - b, front)));
}
struct Arm {
    mat3 upper, lower, hand;
};
mat3 blend(mat3 a, mat3 b, float weight) {
    return glm::mat3_cast(glm::slerp(glm::quat_cast(a), glm::quat_cast(b), weight));
}
// Solve in world space with the original bone lengths, then blend rotations
// so the wrist remains attached even halfway through a change of support.
void reachFor(Arm& arm, const playerRig::Side& side, vec3 shoulder, vec3 target, vec3 pole,
              mat3 hand, vec3 lateral, float weight) {
    const float upper = glm::distance(side.shoulder, side.elbow);
    const float lower = glm::distance(side.elbow, side.wrist);
    const auto offset = target - shoulder;
    const float length = glm::length(offset);
    if (length < .0001f) return;
    const auto axis = offset / length;
    const float d = std::clamp(length, std::abs(upper - lower) + .002f, upper + lower - .002f);
    const float along = .5f * (d + (upper * upper - lower * lower) / d);
    const auto bend = frame(axis, pole)[2];
    const auto elbow = axis * along + bend * std::sqrt(std::max(0.f, upper * upper - along * along));
    const auto forearm = axis * d - elbow;
    arm.upper = blend(arm.upper, frame(-elbow, glm::cross(lateral, -elbow)), weight);
    arm.lower = blend(arm.lower, frame(-forearm, glm::cross(lateral, -forearm)), weight);
    arm.hand = blend(arm.hand, hand, weight);
}

playerRig::HandGoal handGoal(const playerRig::Side& side, const PlayerUpperBody::Target& target,
                             mat3 view, vec3 chestLeft) {
    // A rotating object turns the palm about its contact. Keep arm roll
    // independent so a quarter turn cannot flip the entire elbow chain.
    const auto direction = target.palm - target.elbow;
    if (target.weight <= 0 || glm::dot(direction, direction) < 1e-8f) return {};
    const auto lateral = target.orientation ? chestLeft : view[0];
    const auto relaxed = frame(-direction, glm::cross(lateral, -direction)) * glm::mat3_cast(pitch(-14));
    const auto hand = target.orientation ?
        glm::mat3_cast(*target.orientation) * glm::transpose(side.palmFrame()) : relaxed;
    return {target.palm - hand * (side.palm - side.wrist), target.elbow + .04f * side.s * lateral,
            relaxed[0], hand, target.weight};
}

void poseArm(Arm& arm, const playerRig::Side& side, vec3 shoulder, const PlayerLocomotionPose& pose,
             const PlayerUpperBody& body, int i, mat3 view, const playerRig::HandGoal& goal) {
    if (body.reach > 0) {
        // A held prop flag supplies no grip coordinates. Use a relaxed
        // two-handed reach relative to the view, even on a moving torso.
        const auto offset = view * vec3(-side.s * .067f, -.145f, .42f);
        const auto hand = view * glm::mat3_cast(pitch(83));
        reachFor(arm, side, shoulder, shoulder + offset, side.s * .4f * view[0] - up, hand, hand[0], body.reach);
    }
    const auto& support = pose.supports[i];
    const float brace = pose.vaultSupport * support.weight;
    if (pose.posture > 1 || brace > 0) {
        const auto ground = frame(support.normal, yaw(pose.torsoYaw - 90.f) * front);
        const auto hand = ground * glm::mat3_cast(pitch(76));
        const float weight = std::max(brace, glm::smoothstep(1.f, 1.65f, pose.posture));
        if (brace > 0) {
            // A high reach can reverse the forearm. Interpolating each bone
            // separately can flip the wrist through the wall halfway up.
            const auto freeWrist = shoulder - arm.upper[1] * glm::distance(side.shoulder, side.elbow)
                                            - arm.lower[1] * glm::distance(side.elbow, side.wrist);
            const auto target = glm::mix(freeWrist, support.wrist, weight) + .54f * weight * (1 - weight) * up;
            const auto pole = glm::mix(-arm.upper[1], side.s * ground[0] - ground[2], weight);
            const auto braced = blend(arm.hand, hand, weight);
            reachFor(arm, side, shoulder, target, pole, braced, braced[0], 1);
        } else {
            const auto pole = side.s * ground[0] - .53f * ground[1];
            reachFor(arm, side, shoulder, support.wrist, pole, hand, hand[0], weight);
        }
        if (brace > 0) {
            // Orient the actual palm axes at contact. Each hand has a
            // different bind frame, especially the direction of its thumb.
            const auto fingers = glm::normalize(ground[2] - .14f*ground[1]);
            const auto across = glm::normalize(glm::cross(fingers,-ground[1]));
            const mat3 planted(across, fingers, glm::cross(across,fingers));
            arm.hand = blend(arm.hand,planted * glm::transpose(side.palmFrame()),brace);
        } else {
            const auto roll = glm::angleAxis(side.s * weight * 1.15f, glm::normalize(side.palm - side.wrist));
            arm.hand *= glm::mat3_cast(roll);
        }
    }
    if (goal.weight > 0)
        reachFor(arm, side, shoulder, goal.wrist, goal.elbow - shoulder, goal.hand, goal.rollAxis, goal.weight);
}
} // namespace

glm::mat4 playerRig::soleFrame(const PlayerFootPose& foot) {
    const auto toe = yaw(foot.yawDegrees - 90.f) * front;
    return place({}, foot.sole, frame(foot.normal, toe));
}

PlayerUpperBody::Target punchTarget(const PlayerBodyPose& pose, int hand) {
    const auto fist = std::size_t(hand ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist);
    PlayerUpperBody::Target goal;
    goal.weight = 1;
    goal.palm = vec3(pose.parts[fist][3]);
    goal.elbow = 2.f * vec3(pose.parts[fist - 1][3]) - goal.palm;
    const auto direction = goal.palm - goal.elbow;
    if (glm::length(direction) < .001f) return goal;
    const auto& chest = pose.parts[std::size_t(PlayerBodyPart::upperTorso)];
    const vec3 right = glm::length(vec3(chest[0])) > .001f ? glm::normalize(vec3(chest[0])) : left;
    const auto inward = (hand ? -1.f : 1.f) * right;
    auto along = glm::normalize(direction);
    switch (pose.styles[hand]) {
        case PunchStyle::rightHook:
        case PunchStyle::leftHook: along += .42f * inward; break;
        case PunchStyle::rising: along += .52f * up; break;
        default: break;
    }
    // Let the wrist yield briefly on contact. Rotate around the palm so
    // its measured centre stays at the solved point throughout recovery.
    if (pose.returning & (1u << hand)) {
        const float yield = pose.outcome == PunchOutcome::obstacle ? .34f : .14f;
        along += pose.recoil * yield * up;
    }
    goal.orientation = glm::quat_cast(frame(along, inward));
    return goal;
}

PlayerPalette firstPersonPunchMatrices(const PlayerBodyPose& body, vec3 viewDirection) {
    PlayerPalette skin;
    skin.fill(mat4(1));
    if (!body.enabled) return skin;
    const auto& chest = body.parts[std::size_t(PlayerBodyPart::upperTorso)];
    const auto right = glm::normalize(vec3(chest[0]));
    const auto forward = -glm::normalize(vec3(chest[2]));
    if (glm::length(viewDirection) < .001f) viewDirection = forward;
    const auto viewRight = glm::length(glm::cross(viewDirection, up)) < .001f ? right :
        glm::normalize(glm::cross(viewDirection, up));
    const auto viewUp = glm::cross(viewRight, viewDirection);
    const float scale = glm::length(vec3(chest[0])) / .38f;
    const mat3 torso(-right, glm::normalize(vec3(chest[1])), forward);
    skin[playerRig::chest] = place({0,1.38f,-.025f}, vec3(chest[3]), torso);
    for (int i = 0; i < 2; ++i) {
        const playerRig::Side side(i);
        const auto goal = punchTarget(body, i);
        const auto& upper = body.parts[std::size_t(i ? PlayerBodyPart::rightUpperArm : PlayerBodyPart::leftUpperArm)];
        const auto shoulder = vec3(upper[3]) - .5f * vec3(upper[1]);
        // The tightly folded physical guard sits below the near field. Bring
        // it into the lower corners of the view, fading to the exact solved
        // palm as the arm extends. Never move a physical collision proxy.
        const auto guard = shoulder + scale * (.01f * side.s * right - .017f * torso[1] + .08f * forward);
        // The shoulder can travel forward during recovery. Use the eye as
        // a second reference so a still-extended hand cannot drift inward.
        const float folded = 1.f - glm::smoothstep(.015f, .42f, glm::distance(goal.palm, guard) / scale);
        const float near = 1.f - glm::smoothstep(.46f, .61f, glm::distance(goal.palm, body.eye) / scale);
        const float rest = std::max(body.guard, folded * near);
        const float raised = body.guard * (1.f - .25f * body.recoil);
        const float drop = armLowering(body, i);
        const float apart = body.guardBreak;
        const auto home = body.eye + scale * ((.425f - .055f * raised) * viewDirection +
            (.146f * raised - .137f - .103f * drop - .14f * apart) * viewUp -
            (.197f - .071f * raised + .115f * apart) * side.s * viewRight);
        const auto palm = glm::mix(goal.palm, home, rest);
        const auto guardFrame = frame(.86f * viewUp + (.48f + .38f * drop) * viewDirection +
                                      (.18f - .64f * apart) * side.s * viewRight,
                                      side.s * viewRight);
        const auto rotation = blend(goal.orientation ? glm::mat3_cast(*goal.orientation) : guardFrame,
                                    guardFrame, rest) * glm::transpose(side.palmFrame());
        const auto wrist = palm - rotation * (side.palm - side.wrist);
        const auto elbow = glm::mix(goal.elbow, shoulder - scale *
            (.28f * viewUp + (.09f + .06f * apart) * side.s * viewRight), rest);
        skin[side.collar] = place(side.shoulder, shoulder, torso);
        skin[side.arm] = segment(side.shoulder, side.elbow, shoulder, elbow, -right);
        skin[side.forearm] = segment(side.elbow, side.wrist, elbow, wrist, -right);
        skin[side.hand] = place(side.wrist, wrist, rotation);
    }
    return skin;
}

PlayerSightPoints playerSightPoints(const PlayerPalette& bones) {
    using namespace playerRig;
    PlayerSightPoints result;
    auto& p = result.points;
    p[0] = joint(bones[head], {0, 1.67f, .025f});
    p[1] = joint(bones[chest], {0, 1.35f, -.025f});
    p[2] = joint(bones[pelvis], {0, .89f, -.025f});
    for (int i = 0; i < 2; ++i) {
        const Side side(i);
        p[3+i] = joint(bones[side.arm], side.shoulder);
        p[5+i] = joint(bones[side.shin], side.knee);
    }
    return result;
}

PlayerPalette playerSkinMatrices(const PlayerLocomotionPose& pose, const PlayerUpperBody& body) {
    using namespace playerRig;
    PlayerPalette result;
    result[0] = mat4(1);
    const auto rotate = [](float heading) { return yaw(heading - 90.f); };
    const auto& gait = pose.gait;
    const float planted = pose.airborne ? 0.f : (1.f - pose.vaultSupport) *
        (1.f - .65f * glm::smoothstep(.25f, 4.f, pose.speed));
    const float drive = planted * body.punchReach;
    const float turnIn = planted * body.punchTurn;
    const float hipTurn = -11.f * turnIn;
    const auto hips = rotate(pose.pelvisYaw + hipTurn) * gait.hips;
    // Let the eyes lead a turn. In prone the chest is supported on the
    // ground, leaving the neck to follow the view within its range.
    const float prone = glm::smoothstep(1.f, 2.f, pose.posture);
    const float turn = std::clamp(body.yawOffset, -68.f, 68.f);
    const float tilt = std::clamp(body.pitch, -55.f + 30.f * prone, 55.f - 18.f * prone);
    const float twist = body.torsoFollow * .28f * turn * (1.f - std::max(prone, pose.vaultSupport)) - 20.f * turnIn;
    const float bend = body.torsoFollow * .21f * tilt * (1.f - std::min(std::max(pose.posture, pose.vaultSupport), 1.f));
    const auto torso = rotate(pose.torsoYaw + twist) * gait.hips * gait.chest * pitch(bend);
    const auto view = mat3(body.lean) * glm::mat3_cast(rotate(pose.torsoYaw + turn) * pitch(tilt));
    const vec3 base{0, .89f, -.025f}, waist{0, 1.115f, -.025f};
    result[pelvis] = place(base, pose.pelvis, glm::mat3_cast(hips));
    result[spine] = place(base, pose.pelvis, glm::mat3_cast(glm::slerp(hips, torso, .5f)));
    result[chest] = body.lean * place(waist, joint(result[spine], waist), glm::mat3_cast(torso));
    const auto rest = mat3(result[chest]);
    std::array<HandGoal, 2> goals;
    std::array<float, 2> droop{};
    for (int i = 0; i < 2; ++i) {
        const Side s(i);
        // A free arm hangs from a lowered collar. Give the full reach
        // back to a grab, a physical fist or a weight-bearing palm.
        droop[i] = body.armInjury[i] * (1.f - std::max({body.reach, body.targets[i].weight, pose.vaultSupport})) *
                   (1.f - glm::smoothstep(.2f, 1.15f, pose.posture));
        const auto reach = -glm::mat3_cast(gait.sides[i].arm)[1];
        const float lead = std::max(0.f, -s.s * turnIn);
        const auto collarRotation = glm::angleAxis(-s.s * (.12f * reach.z + .26f * lead), up) *
                                    glm::angleAxis(s.s * (.14f * (1.f + reach.y) - .22f * droop[i]), front);
        result[s.collar] = place(s.collarBase, joint(result[chest], s.collarBase),
                                 rest * glm::mat3_cast(collarRotation));
        goals[i] = handGoal(s, body.targets[i], view, rest[0]);
    }
    auto legs = pose.legs;
    // Rotate each hip socket with the pelvis but leave the sole endpoints
    // fixed. Bend the knees under the weight shift before reaching the palms.
    const auto transfer = rotate(pose.torsoYaw) *
        vec3(.022f * turnIn, -.037f * drive - .046f * planted * body.brace, .048f * drive);
    balanceReach(pose, goals, result, legs, transfer, hipTurn);
    const auto upperBody = mat3(result[chest]);
    const vec3 throat{0, 1.48f, -.028f}, skull{0, 1.56f, .027f};
    // Counter the added reach at the neck to retain the original gaze.
    const auto look = glm::quat_cast(glm::transpose(upperBody) * rest) *
                      gait.head * yaw(turn - twist) * pitch(tilt - bend);
    result[neck] = place(throat, joint(result[chest], throat),
                         upperBody * glm::mat3_cast(glm::slerp(glm::quat(1,0,0,0), look, .4f)));
    result[head] = place(skull, joint(result[neck], skull), upperBody * glm::mat3_cast(look));

    for (int i = 0; i < 2; ++i) {
        const auto& leg = legs[i];
        const auto direction = glm::mat3_cast(rotate(leg.foot.yawDegrees));
        const Side s(i);
        // The knees spread sideways as the player gets down. Carry the
        // lateral axis with the leg to avoid a flip as it passes horizontal.
        const auto roll = [&](vec3 axis) {
            if (pose.posture <= 1) return direction[0];
            const float tilt = glm::radians(90.f * (pose.posture - 1.f));
            const auto reference = -std::cos(tilt) * up - std::sin(tilt) * direction[2];
            const auto transported = glm::quat(reference, glm::normalize(axis)) * direction[0];
            return glm::mix(direction[0], transported, glm::smoothstep(1.f, 1.24f, pose.posture));
        };
        result[s.thigh] = segment(s.hip, s.knee, leg.hip, leg.knee, roll(leg.knee - leg.hip));
        result[s.shin] = segment(s.knee, s.ankle, leg.knee, leg.ankle, roll(leg.ankle - leg.knee));
        // A trailing foot rolls beyond vertical. Use its lateral axis there
        // to keep the toes pointing back as they pass through 90 degrees.
        const auto toe = pose.posture > 1 ? glm::cross(direction[0], leg.foot.normal) : direction[2];
        result[s.foot] = place(s.ankle, leg.ankle, frame(leg.foot.normal, toe));

        auto swing = gait.sides[i].arm;
        auto fold = gait.sides[i].forearm;
        if (droop[i] > 0) {
            swing = glm::slerp(swing, glm::angleAxis(s.s * .17f, front), .84f * droop[i]);
            fold = glm::slerp(fold, pitch(-10.f), .85f * droop[i]);
        }
        const auto upper = upperBody * glm::mat3_cast(swing);
        const auto lower = upper * glm::mat3_cast(fold);
        const auto shoulder = joint(result[s.collar], s.shoulder);
        const auto relaxed = glm::slerp(fold, glm::quat(1,0,0,0), .12f);
        Arm angles{upper, lower, upper * glm::mat3_cast(relaxed)};
        poseArm(angles, s, shoulder, pose, body, i, view, goals[i]);
        const auto elbow = shoulder - angles.upper[1] * glm::distance(s.shoulder, s.elbow);
        const auto wrist = elbow - angles.lower[1] * glm::distance(s.elbow, s.wrist);
        result[s.arm] = segment(s.shoulder, s.elbow, shoulder, elbow, angles.upper[0]);
        result[s.forearm] = segment(s.elbow, s.wrist, elbow, wrist, angles.lower[0]);
        result[s.hand] = place(s.wrist, wrist, angles.hand);
    }
    return result;
}
} // namespace viewer
