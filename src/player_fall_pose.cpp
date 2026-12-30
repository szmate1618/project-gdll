#include "player_fall_pose.hpp"
#include "camera.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
namespace {
using glm::vec3;
using glm::mat4;
const vec3 hip(0,.89f,0), spine(0,1.02f,0), neck(0,1.51f,0);
const vec3 lateral(1,0,0), up(0,1,0), front(0,0,1);
mat4 bend(const mat4& parent, vec3 joint, float degrees, vec3 axis = lateral) {
    return glm::translate(glm::rotate(glm::translate(parent,joint),glm::radians(degrees),axis),-joint);
}
}

RagdollPose playerSkeleton(const PlayerParts& parts) {
    RagdollPose result;
    const auto segment = [&](int i, vec3 from, vec3 to) {
        result.bones[i] = glm::translate(parts[i],from);
        result.tips[i] = vec3(parts[i]*glm::vec4(to,1));
    };
    segment(0,hip,spine);
    segment(1,spine,neck);
    segment(2,neck,{0,1.78f,0});
    for (int i=0; i<2; ++i) {
        const playerRig::Side side(i);
        segment(3+2*i,side.shoulder,side.elbow);
        segment(4+2*i,side.elbow,side.palm);
        segment(7+2*i,side.hip,side.knee);
        segment(8+2*i,side.knee,side.ankle);
    }
    return result;
}

PlayerParts physicalParts(const PlayerPalette& palette) {
    // Keep the live world-space skin transforms for the eleven simulated
    // segments. Fingers, collars and feet follow their parent after release.
    PlayerParts parts;
    parts[0]=palette[playerRig::pelvis];
    parts[1]=palette[playerRig::chest];
    parts[2]=palette[playerRig::head];
    for (int i=0;i<2;++i) {
        const playerRig::Side side(i);
        parts[3+2*i]=palette[side.arm];
        parts[4+2*i]=palette[side.forearm];
        parts[7+2*i]=palette[side.thigh];
        parts[8+2*i]=palette[side.shin];
    }
    return parts;
}

PlayerPalette physicalPalette(const PlayerParts& parts) {
    PlayerPalette palette;
    palette.fill(parts[0]);
    palette[playerRig::chest] = palette[playerRig::spine] = parts[1];
    palette[playerRig::neck] = palette[playerRig::head] = parts[2];
    for (int i=0; i<2; ++i) {
        const playerRig::Side side(i);
        palette[side.collar] = parts[1];
        palette[side.arm] = parts[3+2*i];
        const auto& forearm = parts[4+2*i];
        palette[side.forearm] = forearm;
        // The physical forearm ends at the palm. Cup the fingers over the
        // skull only as the simulated palm actually reaches the ear.
        const auto palm = vec3(forearm*glm::vec4(side.palm,1));
        const auto ear = vec3(parts[2]*glm::vec4(.11f*side.s,1.65f,0,1));
        const float cup = 1.f-glm::smoothstep(.10f,.22f,glm::distance(palm,ear));
        const auto axis = glm::transpose(glm::mat3(forearm))*vec3(parts[2][2]);
        palette[side.hand] = bend(forearm,side.wrist,side.s*36*cup,axis);
        palette[side.thigh] = parts[7+2*i];
        palette[side.shin] = palette[side.foot] = parts[8+2*i];
    }
    return palette;
}

PhysicalPlayerPose playerLaunchPose(vec3 pelvis, float yaw, float progress) {
    const float t = glm::smoothstep(0.f,1.f,progress);
    return playerFallPose(pelvis,yaw,54*t,glm::mix(1.f,.36f,t),0);
}

PhysicalPlayerPose playerFallPose(vec3 pelvis, float yaw, float pitch, float crouch, float curl) {
    PhysicalPlayerPose pose;
    auto& p = pose.parts;
    const auto root = glm::rotate(glm::translate(mat4(1),pelvis),glm::radians(90-yaw),up);
    p[0] = glm::translate(glm::rotate(root,glm::radians(pitch),lateral),-hip);
    p[1] = bend(p[0],spine,glm::mix(27*crouch,18.f,curl));
    p[2] = bend(p[1],neck,glm::mix(-18*crouch,22.f,curl));
    for (int i=0; i<2; ++i) {
        const playerRig::Side side(i);
        // The bind arms splay and the elbows already bend. Work in each
        // elbow's hinge frame so the palms cover the ears.
        const auto down = glm::normalize(side.elbow-side.shoulder);
        const auto hinge = glm::normalize(glm::cross(down,front));
        const auto bind = glm::mat3(-hinge,-down,glm::cross(hinge,down));
        auto shoulder = bend(p[1],side.shoulder,side.s*curl,front);
        shoulder = bend(shoulder,side.shoulder,-side.s*8*curl,up);
        shoulder = bend(shoulder,side.shoulder,glm::mix(-8.f,-62.f,curl));
        const auto align = glm::slerp(glm::quat(1,0,0,0),glm::quat_cast(glm::transpose(bind)),curl);
        p[3+2*i] = glm::translate(glm::translate(shoulder,side.shoulder)*glm::mat4_cast(align),-side.shoulder);
        p[4+2*i] = bend(p[3+2*i],side.elbow,glm::mix(6.f,108.f,curl),hinge);
        p[7+2*i] = bend(p[0],side.hip,glm::mix(-66*crouch,-134.f,curl));
        p[8+2*i] = bend(p[7+2*i],side.knee,glm::mix(127*crouch,142.f,curl));
    }
    return pose;
}

glm::vec3 PhysicalPlayerPose::eye() const {
    return vec3(parts[2]*glm::vec4(0,1.69f,.085f,1));
}

void PhysicalPlayerPose::applyCamera(Camera& camera) const {
    const auto ahead = glm::normalize(vec3(parts[2][2]));
    const auto headUp = glm::normalize(vec3(parts[2][1]));
    const auto right = glm::cross(ahead,up);
    camera.setPosition(eye());
    camera.setOrientation(glm::degrees(std::atan2(ahead.z,ahead.x)),
        glm::degrees(std::asin(glm::clamp(ahead.y,-1.f,1.f))));
    camera.setRollDegrees(glm::degrees(std::atan2(glm::dot(headUp,right),
                                                  glm::dot(headUp,glm::cross(right,ahead)))));
}

PhysicalPlayerPose interpolatePhysicalPose(const PhysicalPlayerPose& a, const PhysicalPlayerPose& b, float t) {
    // Rotate around anatomical joints, not the mesh origin at the boots.
    // Otherwise an upside-down recovery can sweep the head through the floor.
    static const auto rest = [] {
        PlayerParts bind;
        bind.fill(mat4(1));
        return playerSkeleton(bind);
    }();
    constexpr int parent[] = {-1,0,1,1,3,1,5,0,7,0,9};
    PhysicalPlayerPose out;
    for (std::size_t i=0; i<out.parts.size(); ++i) {
        const auto q = glm::slerp(glm::quat_cast(a.parts[i]),glm::quat_cast(b.parts[i]),t);
        out.parts[i] = glm::mat4_cast(glm::normalize(q));
        const auto pivot = rest.bones[i][3];
        const auto anchor = i ? out.parts[parent[i]]*pivot : glm::mix(a.parts[i]*pivot,b.parts[i]*pivot,t);
        out.parts[i][3] = anchor-out.parts[i]*glm::vec4(vec3(pivot),0);
    }
    return out;
}
}
