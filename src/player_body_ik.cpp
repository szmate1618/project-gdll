#include "player_body_ik.hpp"

#include <algorithm>
#include <cmath>

namespace viewer::playerRig {
namespace {
using glm::vec3;
using glm::mat4;

vec3 point(const mat4& matrix, vec3 position) {
    return vec3(matrix * glm::vec4(position, 1));
}

vec3 limit(vec3 v, float maximum) {
    const float length = glm::length(v);
    return length > maximum ? v * (maximum / length) : v;
}

// World-space angular displacement in radians, applied about a live joint.
mat4 around(vec3 center, vec3 rotation) {
    const float angle = glm::length(rotation);
    if (angle < 1e-6f) return mat4(1);
    auto transform = glm::mat4_cast(glm::angleAxis(angle, rotation / angle));
    transform[3] = glm::vec4(center - glm::mat3(transform) * center, 1);
    return transform;
}

vec3 supportedShift(const std::array<PlayerLegPose, 2>& legs, vec3 shift) {
    // Limit horizontal weight transfer, then allow knee flexion so neither
    // leg needs to stretch. A moving foot also keeps its planned trajectory.
    const auto horizontal = limit({shift.x, 0, shift.z}, .065f);
    float low = -.16f, high = .025f;
    for (const auto& leg : legs) {
        const auto d = leg.hip + horizontal - leg.ankle;
        const float reach = glm::distance(leg.hip, leg.knee) + glm::distance(leg.knee, leg.ankle) - .001f;
        const float vertical = reach * reach - d.x * d.x - d.z * d.z;
        if (vertical <= 0 || d.y < .025f) return {};
        low = std::max(low, .025f - d.y);
        high = std::min(high, std::sqrt(vertical) - d.y);
    }
    if (low > high) return {};
    return horizontal + vec3(0, std::clamp(shift.y, low, high), 0);
}

// Preserve the previous knee plane when flexing around locked ankles.
void bend(PlayerLegPose& leg, vec3 shift) {
    const float thigh = glm::distance(leg.hip, leg.knee);
    const float shin = glm::distance(leg.ankle, leg.knee);
    const auto oldAxis = glm::normalize(leg.ankle - leg.hip);
    const auto pole = leg.knee - leg.hip;
    auto radial = pole - oldAxis * glm::dot(oldAxis, pole);
    if (glm::dot(radial, radial) < 1e-10f) {
        // A straight leg has no previous bend plane. Start toward the toe.
        const float yaw = glm::radians(leg.foot.yawDegrees);
        const vec3 toe{std::cos(yaw), 0, std::sin(yaw)};
        radial = toe - oldAxis * glm::dot(oldAxis, toe);
    }
    leg.hip += shift;
    const auto axis = glm::normalize(leg.ankle - leg.hip);
    const auto direction = glm::quat(oldAxis, axis) * glm::normalize(radial);
    const float distance = glm::distance(leg.ankle, leg.hip);
    const float along = .5f * (distance + (thigh * thigh - shin * shin) / distance);
    leg.knee = leg.hip + along * axis + std::sqrt(std::max(0.f, thigh * thigh - along * along)) * direction;
}
} // namespace

void applyKick(PlayerLocomotionPose& pose, KickPose kick, float bodyYawDegrees) {
    if (!kick.active() || pose.airborne || pose.vaultSupport > 0) return;
    const float t = kick.elapsed;
    const float lift = glm::smoothstep(0.f, .17f, t) * (1 - glm::smoothstep(.38f, kickDurationSeconds, t));
    if (lift <= 0) return;
    const float extend = glm::smoothstep(.13f, kickImpactSeconds, t) * (1 - glm::smoothstep(.29f, .46f, t));
    const float yaw = glm::radians(bodyYawDegrees);
    const vec3 forward(std::cos(yaw), 0, std::sin(yaw)), up(0, 1, 0);
    const int side = kick.right ? 1 : 0;
    const float support = kick.right ? -1.f : 1.f;
    const auto across = glm::cross(forward, up) * support;
    const auto shift = supportedShift(pose.legs, lift * (.045f * across - .025f * up + .04f * extend * forward));
    pose.pelvis += shift;
    bend(pose.legs[1-side], shift);
    pose.gait.lean({-.18f * extend, .09f * support * lift});

    // Chamber the knee, drive the heel, then fold the shin before lowering
    // the thigh. Interpolating rotations keeps both segment lengths intact.
    auto& leg = pose.legs[side];
    const auto swing = [&](vec3 limb, float angle) {
        const auto radians = glm::radians(angle);
        const auto target = std::sin(radians) * forward - std::cos(radians) * up;
        const auto turn = glm::quat(glm::normalize(limb), target);
        return glm::slerp(glm::quat(1,0,0,0), turn, lift) * limb;
    };
    const auto thigh = swing(leg.knee - leg.hip, 106.f + 16.f * extend);
    const auto shin = swing(leg.ankle - leg.knee, -12.f + 102.f * extend);
    leg.hip += shift;
    leg.knee = leg.hip + thigh;
    leg.ankle = leg.knee + shin;
    leg.planted = false;
    const float flex = glm::radians(70.f * extend);
    leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, std::cos(flex) * up - std::sin(flex) * forward, lift));
    leg.foot.sole = leg.ankle - .085f * leg.foot.normal;
    leg.foot.yawDegrees += lift * std::remainder(bodyYawDegrees - leg.foot.yawDegrees, 360.f);
    for (int i = 0; i < 2; ++i) {
        auto& arm = pose.gait.sides[i];
        const auto spread = glm::angleAxis(i ? -.36f : .36f, vec3(0,0,1));
        arm.arm = glm::slerp(arm.arm, spread * glm::angleAxis(i == side ? .24f : -.6f, vec3(1,0,0)), lift);
        arm.forearm = glm::slerp(arm.forearm, glm::angleAxis(-.87f, vec3(1,0,0)), lift);
    }
}

void balanceReach(const PlayerLocomotionPose& pose, const std::array<HandGoal, 2>& goals,
                  PlayerPalette& skin, std::array<PlayerLegPose, 2>& legs, vec3 transfer, float hipTurn) {
    if (pose.reachBalance <= 0) return;
    const float weight = goals[0].weight + goals[1].weight;
    if (weight <= 0) return;
    const Side reference(0);
    // Keep a little elbow flexion before reaching the hard arm limit.
    const float comfortable = glm::distance(reference.shoulder, reference.elbow) +
                              glm::distance(reference.elbow, reference.wrist) - .045f;
    // Load the supporting leg before distributing any remaining hand error.
    // The following reach passes share the same displacement budget.
    vec3 shift{};
    if (glm::dot(transfer,transfer) > 0) {
        shift = supportedShift(legs, transfer * pose.reachBalance);
        for (const int bone : {pelvis, spine, chest, Side(0).collar, Side(1).collar})
            skin[bone][3] += glm::vec4(shift, 0);
    }
    // Each pass distributes both reach errors simultaneously. The cross
    // products project positional error onto each joint's rotation axes.
    // Per-pass limits bound the total tilt even for unreachable contacts.
    constexpr int passes = 6;
    for (int pass = 0; pass < passes; ++pass) {
        const auto base = pose.pelvis + shift;
        const auto waist = point(skin[chest], {0, 1.115f, -.025f});
        vec3 displacement{}, back{}, ribs{};
        std::array<vec3, 2> shoulderTurn{};
        bool moving = false;
        for (int i = 0; i < 2; ++i) {
            if (goals[i].weight <= 0) continue;
            const Side side(i);
            const auto shoulder = point(skin[side.collar], side.shoulder);
            const auto delta = goals[i].wrist - shoulder;
            const float distance = glm::length(delta);
            if (distance <= comfortable + .0001f) continue;
            const auto error = pose.reachBalance * goals[i].weight * limit(delta * (1 - comfortable / distance), .22f);
            const auto joint = point(skin[side.collar], side.collarBase);
            shoulderTurn[i] = limit(5.f * glm::cross(shoulder - joint, error), .065f);
            displacement += error;
            back += glm::cross(shoulder - base, error);
            ribs += glm::cross(shoulder - waist, error);
            moving = true;
        }
        if (!moving) break;
        const float scale = 1.f / std::max(1.f, weight);
        const auto next = supportedShift(legs, shift + scale * vec3(.19f,.44f,.19f) * displacement);
        const auto step = next - shift;
        shift = next;
        skin[pelvis][3] += glm::vec4(step, 0);
        auto spineMove = around(base, limit(1.25f * scale * back, .048f));
        spineMove[3] += glm::vec4(step, 0);
        const auto chestMove = spineMove * around(waist, limit(1.8f * scale * ribs, .055f));
        skin[spine] = spineMove * skin[spine];
        skin[chest] = chestMove * skin[chest];
        for (int i = 0; i < 2; ++i) {
            const Side side(i);
            auto& collar = skin[side.collar];
            collar = chestMove * around(point(collar, side.collarBase), shoulderTurn[i]) * collar;
        }
    }
    if (glm::dot(shift, shift) > 0 || hipTurn != 0) {
        const auto turn = glm::angleAxis(glm::radians(-hipTurn), vec3(0,1,0));
        for (auto& leg : legs) {
            const auto socket = leg.hip - pose.pelvis;
            bend(leg, shift + (turn * socket - socket));
        }
    }
}
} // namespace viewer::playerRig
