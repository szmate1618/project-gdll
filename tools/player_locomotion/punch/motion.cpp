#include "motion.hpp"

#include <algorithm>
#include <cmath>

namespace punch {
using namespace viewer;
using glm::vec3;

static glm::mat3 facingFrame(float sign, vec3 direction) {
    const auto along = glm::normalize(direction);
    const auto top = glm::normalize(glm::cross(along, vec3(-sign, 0, 0)));
    return glm::mat3(top, along, glm::cross(top, along));
}

PlayerPalette poseFor(const PlayerLocomotionPose& base, const Trial& input) {
    // The preview stands at the origin facing -Z. Offsets and targets are in metres.
    auto pose = base;
    float t = input.age();
    float side = input.active ? 1.f : -1.f;
    float lean = ease(t, .005f, .21f) * (1 - ease(t, .235f, .48f));
    float load = ease(t, 0, .065f) * (1 - ease(t, .065f, .165f));
    const auto kind = input.kind;
    pose.pelvis.x += side * (.033f * load - .043f * lean);
    pose.pelvis.y -= .072f + load * (kind == Rising ? .067f : .024f) - .02f * lean;
    pose.pelvis.z += .023f - .061f * lean;
    pose.pelvisYaw = -74.f - side * 12.f * lean;
    pose.gait.hips = glm::quat(1, 0, 0, 0);
    const auto heading = glm::radians(pose.pelvisYaw);
    for (int i : {0, 1}) {
        auto& leg = pose.legs[i];
        float sign = i ? 1.f : -1.f;
        vec3 off(sign * .081f, 0, sign * .15f);
        leg.foot.sole += off;
        leg.ankle += off;
        leg.foot.yawDegrees += i ? 19.f : -6.f;
        leg.landing = leg.foot;
        leg.hip = pose.pelvis + sign * .095f * vec3(-std::sin(heading), 0, std::cos(heading));
        vec3 axis = leg.ankle - leg.hip;
        vec3 pole = (i ? vec3(.39f, 0, -1) : vec3(-.25f, 0, -1));
        pole = glm::normalize(pole - axis * (glm::dot(axis, pole) / glm::dot(axis, axis)));
        leg.knee =
            .5f * (leg.hip + leg.ankle) + pole * std::sqrt(std::max(0.f, .43f * .43f - .25f * glm::dot(axis, axis)));
    }
    // Original, non-looping upper-body layer. Root motion stays in locomotion.
    auto twist = glm::angleAxis(side * ((kind == Arc ? .54f : .36f) * lean - .13f * load), vec3(0, 1, 0)) *
                 glm::angleAxis(.11f + .075f * lean, vec3(1, 0, 0)) *
                 glm::angleAxis(side * (kind == Rising ? .08f : .03f) * (load - lean), vec3(0, 0, 1));
    pose.gait.chest = pose.gait.chest * twist;
    pose.gait.head = glm::inverse(twist) * pose.gait.head;
    PlayerUpperBody body;
    for (int i : {0, 1}) {
        auto& target = body.targets[i];
        float s = i ? 1 : -1;
        float breath = std::sin(float(input.time) * 4.6f + s * .4f);
        vec3 home(s * .224f, 1.524f + .008f * breath, -.395f - .012f * breath);
        vec3 dir(-.22f * s, .83f, -.5f);
        vec3 pole(s * .315f, 1.092f, -.12f);
        vec3 p = home;
        if (i == input.active && t < .50f) {
            float strike = ease(t, .055f, .214f), retract = ease(t, .225f, .476f), hit = strike * (1 - retract);
            const float arch = std::sin(glm::pi<float>() * strike) * (1 - retract);
            p += load * vec3(s * .056f, -.015f, .074f);
            if (kind == Straight) {
                p = glm::mix(p, vec3(s * .026f, 1.644f, -.715f), hit);
                dir = glm::mix(dir, vec3(-.25f * s, .18f, -1), hit);
            } else if (kind == Arc) {
                p = glm::mix(p, vec3(-s * .126f, 1.615f, -.591f), hit);
                p += arch * vec3(.245f * s, .024f, -.078f);
                pole += vec3(s * .235f, .365f, -.24f) * (.45f * arch + hit);
                dir = glm::mix(dir, vec3(-.85f * s, .15f, -.4f), hit);
            } else {
                p += vec3(.055f * s, -.30f, .006f) * (load + .20f * arch);
                p = glm::mix(p, vec3(.046f * s, 1.74f, -.535f), hit);
                p += arch * vec3(0, -.076f, -.113f);
                pole += vec3(-.08f * s, -.04f, -.2f) * hit;
                dir = glm::mix(dir, vec3(-.07f * s, .87f, -.24f), hit);
            }
            p += vec3(.044f * s, -.05f, .036f) * std::sin(retract * glm::pi<float>());
        } else if (i != input.active) {
            p += vec3(-s * .035f, .055f, .036f) * lean;
        }
        target.weight = 1;
        target.palm = p;
        target.orientation = glm::quat_cast(facingFrame(s, dir));
        target.elbow = pole;
    }
    return playerSkinMatrices(pose, body);
}

} // namespace punch
