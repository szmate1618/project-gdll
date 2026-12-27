#include "player_body_pose.hpp"
#include "affine_transform.hpp"
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

namespace viewer {
namespace {
glm::vec3 dimensions(const glm::mat4& m) {
    return {glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2]))};
}
glm::quat orientation(const glm::mat4& m, glm::vec3 size) {
    return glm::normalize(glm::quat_cast(glm::mat3(glm::vec3(m[0])/size.x, glm::vec3(m[1])/size.y, glm::vec3(m[2])/size.z)));
}
}
bool validPlayerBodyPose(const PlayerBodyPose& pose) {
    const auto weight = [](float x) { return x >= 0 && x <= 1; };
    if (!weight(pose.guard) || !weight(pose.recoil) || !weight(pose.guardBreak) ||
        !weight(pose.armInjury.x) || !weight(pose.armInjury.y) ||
        pose.outcome > PunchOutcome::block) return false;
    if (!pose.enabled) return pose.striking == 0 && pose.returning == 0 && pose.ready == 0 && pose.guardBreak == 0;
    if (pose.ready > 3 || (pose.ready & pose.striking)) return false;
    for (int i = 0; i < 2; ++i) {
        const auto style = pose.styles[i];
        if (style > PunchStyle::rising || punchRight(style, i != 0) != (i != 0)) return false;
        if (style != PunchStyle::straight && !((pose.striking | pose.returning) & (1u << i))) return false;
    }
    if (pose.striking > 3 || pose.returning > 3 || (pose.striking & pose.returning)) return false;
    for (int axis=0; axis<3; ++axis) if (!std::isfinite(pose.eye[axis])) return false;
    for (const auto& m : pose.parts) {
        for (int c=0; c<4; ++c) for (int r=0; r<4; ++r) if (!std::isfinite(m[c][r])) return false;
        if (std::abs(m[0].w)>1e-5f || std::abs(m[1].w)>1e-5f || std::abs(m[2].w)>1e-5f || std::abs(m[3].w-1)>1e-5f ||
            glm::distance(glm::vec3(m[3]),pose.eye)>3) return false;
        const auto size = dimensions(m);
        if (glm::any(glm::lessThan(size,glm::vec3(.02f))) || glm::any(glm::greaterThan(size,glm::vec3(3)))) return false;
        const glm::mat3 rotation{glm::vec3(m[0])/size.x,glm::vec3(m[1])/size.y,glm::vec3(m[2])/size.z};
        if (std::abs(glm::determinant(rotation)-1)>.001f || std::abs(glm::dot(rotation[0],rotation[1]))>.001f ||
            std::abs(glm::dot(rotation[0],rotation[2]))>.001f || std::abs(glm::dot(rotation[1],rotation[2]))>.001f) return false;
    }
    return true;
}
PlayerBodyPose interpolatePlayerBodyPose(const PlayerBodyPose& a, const PlayerBodyPose& b, float t) {
    if (a.enabled && b.enabled && glm::distance(a.eye,b.eye)>2) return b;
    auto pose = b;
    pose.armInjury = glm::mix(a.armInjury,b.armInjury,t);
    if (!a.enabled || !b.enabled) return pose;
    pose.eye = glm::mix(a.eye,b.eye,t);
    pose.guard = glm::mix(a.guard,b.guard,t);
    pose.recoil = glm::mix(a.recoil,b.recoil,t);
    pose.guardBreak = glm::mix(a.guardBreak,b.guardBreak,t);
    for (std::size_t p=0; p<pose.parts.size(); ++p) {
        const auto before = dimensions(a.parts[p]), after = dimensions(b.parts[p]);
        const auto center = glm::mix(glm::vec3(a.parts[p][3]), glm::vec3(b.parts[p][3]), t);
        const auto rotation = glm::slerp(orientation(a.parts[p], before), orientation(b.parts[p], after), t);
        pose.parts[p] = glm::scale(poseTransform(center, rotation), glm::mix(before, after, t));
    }
    return pose;
}
} // namespace viewer
