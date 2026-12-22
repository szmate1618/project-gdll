#include "mannequin.hpp"

#include "course.hpp"
#include "player_fists.hpp"
#include "player_model.hpp"

#include <cmath>

namespace locomotion {
namespace {
using glm::vec3;
using glm::mat3;
using namespace viewer::playerRig;
constexpr vec3 up{0, 1, 0}, front{0, 0, 1};
constexpr vec3 shell{.94f, .95f, .94f}, joint{.16f, .22f, .28f}, orange{1.f, .48f, .12f};

mat3 frame(vec3 y, vec3 z) {
    y = glm::normalize(y);
    const auto x = glm::normalize(glm::cross(y, z));
    return {x, y, glm::cross(x, y)};
}

void part(Mesh& mesh, int bone, vec3 color, vec3 a, vec3 b, float top, float bottom, float depth = 1) {
    const auto basis = frame(a - b, front);
    const glm::vec4 skin{float(bone), 0, 0, 0};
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

} // namespace

Mesh dressedPlayer(const std::filesystem::path& model, const std::filesystem::path& key,
                   const viewer::PlayerOutfit& outfit) {
    const viewer::PlayerFistMesh parts(model.empty() ? viewer::playerModel({}, {}) : viewer::loadPlayerSkin(model, key),
                                       outfit);
    Mesh mesh;
    for (const auto* part : {&parts.torso, &parts.arms[0], &parts.arms[1], &parts.open[0], &parts.open[1]}) {
        for (const auto& v : *part) {
            const auto color = v.garment.a > 0 ? vec3(v.garment) : shell;
            mesh.push_back({v.position, color, v.joints, v.weights});
        }
    }
    return mesh;
}

Mesh mannequin(const std::filesystem::path& model, const std::filesystem::path& key) {
    Mesh mesh;
    if (!model.empty()) {
        for (const auto& v : viewer::loadPlayerSkin(model, key))
            mesh.push_back({v.position, shell, v.joints, v.weights});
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
        part(mesh, s.hand, joint, s.wrist, s.wrist - up * .126f + front * .034f, .041f, .032f, 1.3f);
    }
    return mesh;
}

void drawParcel(Mesh& mesh, const Parcel& box) {
    const auto cuboid = [&](vec3 center, vec3 size, vec3 color) {
        vec3 p[8];
        for (int i = 0; i < 8; ++i) {
            const vec3 sign{i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f};
            p[i] = box.center + box.rotation * (center + sign * size);
        }
        for (int i : {0,2,3, 0,3,1, 4,5,7, 4,7,6, 0,4,6, 0,6,2,
                      1,3,7, 1,7,5, 0,1,5, 0,5,4, 2,6,7, 2,7,3})
            mesh.push_back({p[i], color});
    };
    cuboid({}, box.extent, {.95f,.48f,.17f});
    cuboid({0,.12f,0}, {.205f,.024f,.165f}, {1,.65f,.24f});
    for (float x : {-.11f,.11f}) cuboid({x,0,0}, {.018f,.146f,.167f}, {.22f,.33f,.39f});
}

void drawContacts(Mesh& mesh, const viewer::PlayerLocomotionPose& pose) {
    for (int side = 0; side < 2; ++side) {
        const auto& leg = pose.legs[side];
        const auto color = leg.planted ? vec3{.04f, .86f, .72f} : orange;
        // Follow the rendered knee after the pelvis shifts for a reach.
        const Side limb(side);
        part(mesh, limb.shin, color, limb.knee + .027f * up, limb.knee - .027f * up, .071f, .071f);
        const auto& arm = pose.supports[side];
        const bool brace = pose.vaultSupport * arm.weight > 0;
        if (pose.airborne && !brace) continue;
        const auto contact = pose.posture > 1 || brace ?
            viewer::PlayerFootPose{arm.wrist, arm.normal} : leg.landing;
        const auto tangent = frame(contact.normal, front);
        for (int i = 0; i < 48; ++i) {
            const float angle = glm::radians(7.5f * i);
            const float next = glm::radians(7.5f * (i + 1));
            const vec3 a = tangent * vec3(std::cos(angle), 0, std::sin(angle));
            const vec3 b = tangent * vec3(std::cos(next), 0, std::sin(next));
            for (auto p : {.164f*a, .179f*a, .179f*b, .179f*b, .164f*b, .164f*a})
                mesh.push_back({contact.sole + .008f * contact.normal + p, color});
        }
    }
}
} // namespace locomotion
