#include "mannequin.hpp"

#include "model.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>

namespace locomotion {
namespace {
using glm::vec3;
using glm::mat3;
using glm::mat4;
constexpr vec3 up{0, 1, 0}, front{0, 0, 1};
constexpr vec3 shell{.94f, .95f, .94f}, joint{.16f, .22f, .28f}, orange{1.f, .48f, .12f};
constexpr int pelvis = 1, chest = 2, head = 3;

// Joint centres measured on the 1.8 m mannequin in its +Z facing rest pose.
struct Side {
    explicit Side(int i) : s(i == 0 ? 1.f : -1.f), thigh(4 + 5 * i) {}
    float s;
    int thigh, shin = thigh + 1, foot = thigh + 2, arm = thigh + 3, forearm = thigh + 4;
    vec3 hip{.096f * s, .89f, -.025f}, knee{.13f * s, .485f, -.058f}, ankle{.163f * s, .085f, -.095f};
    vec3 shoulder{.19f * s, 1.425f, -.06f}, elbow{.255f * s, 1.167f, -.085f}, wrist{.296f * s, .895f, .028f};
};

mat3 frame(vec3 y, vec3 z) {
    y = glm::normalize(y);
    const auto x = glm::normalize(glm::cross(y, z));
    return {x, y, glm::cross(x, y)};
}
mat4 place(vec3 source, vec3 target, mat3 rotation) {
    mat4 result(rotation);
    result[3] = {target - rotation * source, 1};
    return result;
}
mat4 segment(vec3 a, vec3 b, vec3 start, vec3 end, vec3 lateral) {
    // Keep roll stable when a forearm swings through horizontal.
    auto basis = frame(start - end, glm::cross(lateral, start - end));
    basis[1] *= glm::distance(start, end) / glm::distance(a, b);
    return place(a, start, basis * glm::transpose(frame(a - b, front)));
}

void part(Mesh& mesh, int bone, vec3 color, vec3 a, vec3 b, float top, float bottom, float depth = 1) {
    const auto basis = frame(a - b, front);
    const vec3 skin{float(bone), 0, 0};
    auto ring = [&](int i) {
        const float angle = glm::radians(30.f * i);
        return basis * vec3{std::cos(angle), 0, depth * std::sin(angle)};
    };
    for (int i = 0; i < 12; ++i) {
        const auto u = ring(i), v = ring(i + 1);
        const vec3 p = a + top * u, q = a + top * v, r = b + bottom * v, t = b + bottom * u;
        for (auto point : {p, q, r, r, t, p, a, q, p, b, t, r}) mesh.push_back({point, color, skin});
    }
}

// The private mesh is optional. Its topology and proportions are specific to
// Human+LowPoly1. These approximate two-joint weights are for this demo only.
vec3 binding(vec3 point) {
    const float x = std::abs(point.x), y = point.y;
    const Side side(point.x > 0 ? 0 : 1);
    auto blend = [](int a, int b, float t) { return vec3{float(a), float(b), t}; };
    if ((y < 1.f && x < .215f) || y < .70f) {
        if (y < .27f) return blend(side.foot, side.shin, glm::smoothstep(.055f, .135f, y));
        if (y < .62f) return blend(side.shin, side.thigh, glm::smoothstep(.414f, .558f, y));
        return blend(side.thigh, pelvis, glm::smoothstep(.74f, .94f, y));
    }
    if (x > .175f && y < 1.51f) {
        if (y < 1.28f) return blend(side.forearm, side.arm, glm::smoothstep(1.11f, 1.21f, y));
        const float sleeve = glm::smoothstep(.17f, .234f, x) * (1.f - glm::smoothstep(1.415f, 1.5f, y));
        return blend(chest, side.arm, sleeve);
    }
    if (y > 1.45f) return blend(chest, head, glm::smoothstep(1.49f, 1.57f, y));
    return blend(pelvis, chest, glm::smoothstep(.91f, 1.31f, y));
}
} // namespace

Mesh mannequin(const std::filesystem::path& privateModel) {
    Mesh mesh;
    if (!privateModel.empty()) {
        const auto model = viewer::loadModel(privateModel);
        if (model.draws.size() != 1 || std::abs(model.boundsMax.y - model.boundsMin.y - 1.8f) > .01f)
            throw std::runtime_error("Expected the single 1.8 m Human+LowPoly1 mesh");
        const auto& draw = model.draws.front();
        const auto& primitive = model.primitives.at(draw.primitive);
        for (auto i : primitive.indices) {
            const vec3 p(draw.transform * glm::vec4(primitive.vertices.at(i).position, 1));
            mesh.push_back({p, shell, binding(p)});
        }
        return mesh;
    }
    // Built-in articulated figure keeps a clean checkout playable.
    part(mesh, pelvis, joint, {0, 1.17f, 0}, {0, .86f, -.025f}, .125f, .152f, .8f);
    part(mesh, chest, shell, {0, 1.47f, -.04f}, {0, 1.14f, 0}, .198f, .135f, .72f);
    part(mesh, chest, joint, {0, 1.56f, .015f}, {0, 1.46f, -.04f}, .055f, .076f);
    part(mesh, head, shell, {0, 1.80f, .04f}, {0, 1.73f, .05f}, .065f, .106f, 1.09f);
    part(mesh, head, joint, {0, 1.73f, .05f}, {0, 1.65f, .06f}, .106f, .1f, 1.12f);
    part(mesh, head, shell, {0, 1.65f, .06f}, {0, 1.555f, .065f}, .10f, .063f);
    for (int i = 0; i < 2; ++i) {
        const Side s(i);
        part(mesh, s.thigh, joint, s.hip, s.knee, .083f, .055f);
        part(mesh, s.thigh, shell, s.hip - up * .04f, s.knee + up * .052f, .087f, .063f);
        part(mesh, s.shin, joint, s.knee, s.ankle, .055f, .038f);
        part(mesh, s.shin, shell, s.knee - up * .041f, s.ankle + up * .015f, .066f, .038f);
        part(mesh, s.foot, joint, s.ankle + front * .042f, s.ankle - up * .085f + front * .062f, .048f, .062f, 2.12f);
        part(mesh, s.arm, orange, s.shoulder + up * .043f, s.shoulder - up * .066f, .058f, .076f);
        part(mesh, s.arm, joint, s.shoulder, s.elbow, .067f, .042f);
        part(mesh, s.forearm, shell, s.elbow, s.wrist, .049f, .034f);
        part(mesh, s.forearm, joint, s.wrist, s.wrist - up * .126f + front * .034f, .041f, .032f, 1.3f);
    }
    return mesh;
}

Palette poseMatrices(const viewer::PlayerLocomotionPose& pose) {
    Palette result;
    result[0] = mat4(1);
    const auto rotate = [](float yaw) { return mat3(glm::rotate(mat4(1), glm::radians(90.f - yaw), up)); };
    const auto torso = rotate(pose.torsoYaw);
    const auto lean = mat3(glm::rotate(mat4(1), .025f * std::min(pose.speed, 6.f), vec3{1, 0, 0}));
    const vec3 base{0, .89f, -.025f}, neck{0, 1.52f, 0};
    result[pelvis] = place(base, pose.pelvis, rotate(pose.pelvisYaw));
    result[chest] = place(base, pose.pelvis, torso * lean);
    result[head] = place(neck, vec3(result[chest] * glm::vec4(neck, 1)), torso);
    for (int i = 0; i < 2; ++i) {
        const auto& leg = pose.legs[i];
        const auto direction = rotate(leg.foot.yawDegrees);
        const Side s(i);
        result[s.thigh] = segment(s.hip, s.knee, leg.hip, leg.knee, direction[0]);
        result[s.shin] = segment(s.knee, s.ankle, leg.knee, leg.ankle, direction[0]);
        result[s.foot] = place(s.ankle, leg.ankle, frame(leg.foot.normal, direction[2]));

        // Opposite arm swing follows actual ankle separation.
        const float swing = glm::dot(pose.legs[1-i].ankle - leg.ankle, torso[2]) * .75f;
        const auto shoulder = vec3(result[chest] * glm::vec4(s.shoulder, 1));
        const float flex = .2f + .15f * std::min(pose.speed, 6.f);
        const auto elbow = shoulder + torso * vec3(.064f * s.s, -.26f * std::cos(swing - .22f),
                                                   .26f * std::sin(swing - .22f));
        const auto wrist = elbow + torso * vec3(.022f * s.s, -.295f * std::cos(swing + flex),
                                                .295f * std::sin(swing + flex));
        result[s.arm] = segment(s.shoulder, s.elbow, shoulder, elbow, torso[0]);
        result[s.forearm] = segment(s.elbow, s.wrist, elbow, wrist, torso[0]);
    }
    return result;
}

void drawContacts(Mesh& mesh, const viewer::PlayerLocomotionPose& pose) {
    for (const auto& leg : pose.legs) {
        const auto color = leg.planted ? vec3{.04f, .86f, .72f} : orange;
        const auto& contact = leg.landing;
        const auto tangent = frame(contact.normal, front);
        for (int i = 0; i < 48; ++i) {
            const float angle = glm::radians(7.5f * i);
            const float next = glm::radians(7.5f * (i + 1));
            const vec3 a = tangent * vec3(std::cos(angle), 0, std::sin(angle));
            const vec3 b = tangent * vec3(std::cos(next), 0, std::sin(next));
            for (auto p : {.164f*a, .179f*a, .179f*b, .179f*b, .164f*b, .164f*a})
                mesh.push_back({contact.sole + .008f * contact.normal + p, color});
        }
        part(mesh, 0, color, leg.knee + .027f * up, leg.knee - .027f * up, .071f, .071f);
    }
}
} // namespace locomotion
