#include "player_rig.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
using glm::vec3;
using glm::mat3;
using glm::mat4;
constexpr vec3 up{0, 1, 0}, front{0, 0, 1};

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
} // namespace

PlayerPalette playerSkinMatrices(const PlayerLocomotionPose& pose, float pitchDegrees, const mat4& lean) {
    using namespace playerRig;
    PlayerPalette result;
    result[0] = mat4(1);
    const auto rotate = [](float yaw) { return glm::angleAxis(glm::radians(90.f - yaw), up); };
    const auto& gait = pose.gait;
    const auto hips = rotate(pose.pelvisYaw) * gait.hips;
    const auto torso = rotate(pose.torsoYaw) * gait.hips * gait.chest;
    const vec3 base{0, .89f, -.025f}, waist{0, 1.115f, -.025f};
    result[pelvis] = place(base, pose.pelvis, glm::mat3_cast(hips));
    result[spine] = place(base, pose.pelvis, glm::mat3_cast(glm::slerp(hips, torso, .5f)));
    result[chest] = lean * place(waist, joint(result[spine], waist), glm::mat3_cast(torso));
    const auto upperBody = mat3(result[chest]);
    const vec3 throat{0, 1.48f, -.028f}, skull{0, 1.56f, .027f};
    const auto look = gait.head * glm::angleAxis(glm::radians(-std::clamp(pitchDegrees, -50.f, 50.f)), vec3(1,0,0));
    result[neck] = place(throat, joint(result[chest], throat),
                         upperBody * glm::mat3_cast(glm::slerp(glm::quat(1,0,0,0), look, .4f)));
    result[head] = place(skull, joint(result[neck], skull), upperBody * glm::mat3_cast(look));

    for (int i = 0; i < 2; ++i) {
        const auto& leg = pose.legs[i];
        const auto direction = glm::mat3_cast(rotate(leg.foot.yawDegrees));
        const Side s(i);
        result[s.thigh] = segment(s.hip, s.knee, leg.hip, leg.knee, direction[0]);
        result[s.shin] = segment(s.knee, s.ankle, leg.knee, leg.ankle, direction[0]);
        result[s.foot] = place(s.ankle, leg.ankle, frame(leg.foot.normal, direction[2]));

        // The clips supply shoulder-relative arm directions. Move the socket
        // slightly with reach, keeping the recorded upper and lower arm angles.
        const auto arm = glm::mat3_cast(gait.sides[i].arm);
        const auto reach = -arm[1];
        const auto collarRotation = glm::angleAxis(-s.s * .12f * reach.z, up) *
                                    glm::angleAxis(s.s * .14f * (1.f + reach.y), front);
        const vec3 collarBase{.045f * s.s, 1.43f, -.04f};
        result[s.collar] = place(collarBase, joint(result[chest], collarBase),
                                 upperBody * glm::mat3_cast(collarRotation));
        const auto upper = upperBody * arm;
        const auto lower = upper * glm::mat3_cast(gait.sides[i].forearm);
        const auto shoulder = joint(result[s.collar], s.shoulder);
        const auto elbow = shoulder - upper[1] * glm::distance(s.shoulder, s.elbow);
        const auto wrist = elbow - lower[1] * glm::distance(s.elbow, s.wrist);
        result[s.arm] = segment(s.shoulder, s.elbow, shoulder, elbow, upper[0]);
        result[s.forearm] = segment(s.elbow, s.wrist, elbow, wrist, lower[0]);
        const auto relaxed = glm::slerp(gait.sides[i].forearm, glm::quat(1,0,0,0), .12f);
        result[s.hand] = place(s.wrist, wrist, upper * glm::mat3_cast(relaxed));
    }
    return result;
}
} // namespace viewer
