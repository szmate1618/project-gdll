#define GLM_ENABLE_EXPERIMENTAL
#include "zombie_animation_blend.hpp"

#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <algorithm>
#include <functional>
#include <stdexcept>

namespace viewer {
namespace {
glm::mat4 blendLocal(const glm::mat4& from, const glm::mat4& to, float weight) {
    glm::vec3 scale, translation, skew;
    glm::vec4 perspective;
    glm::quat a, b;
    if (!glm::decompose(from, scale, a, translation, skew, perspective) ||
        !glm::decompose(to, scale, b, translation, skew, perspective))
        throw std::runtime_error("Cannot blend a singular zombie bone transform");
    a = glm::normalize(a); b = glm::normalize(b);
    // Keep the residual stretch, including shear/reflection from asset imports.
    const auto stretchA = glm::transpose(glm::mat3_cast(a)) * glm::mat3(from);
    const auto stretchB = glm::transpose(glm::mat3_cast(b)) * glm::mat3(to);
    glm::mat4 result(glm::mat3_cast(glm::slerp(a, b, weight)) *
                     (stretchA * (1 - weight) + stretchB * weight));
    result[3] = glm::mix(from[3], to[3], weight);
    return result;
}
}

float zombieAnimationBlendWeight(float elapsed) {
    const float t = std::clamp(elapsed / zombieAnimationBlendSeconds, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

std::vector<glm::mat4> blendZombiePose(const AnimatedModel& asset,
    const std::vector<glm::mat4>& from, const std::vector<glm::mat4>& to, float weight) {
    const auto count = asset.skeleton.size();
    if (from.size() != count || to.size() != count)
        throw std::invalid_argument("Zombie blend pose does not match skeleton");
    if (weight <= 0) return from;
    if (weight >= 1) return to;
    std::vector<glm::mat4> result(count);
    std::vector<unsigned char> visited(count);
    // glTF joints need not be ordered parent before child.
    const std::function<void(std::size_t)> solve = [&](std::size_t bone) {
        if (visited[bone] == 2) return;
        if (visited[bone] == 1) throw std::runtime_error("Cyclic zombie skeleton");
        visited[bone] = 1;
        const int parent = asset.skeleton[bone].parent;
        if (parent >= 0) {
            if (std::size_t(parent) >= count) throw std::runtime_error("Invalid zombie bone parent");
            solve(std::size_t(parent));
            const auto localA = glm::inverse(from[parent]) * from[bone];
            const auto localB = glm::inverse(to[parent]) * to[bone];
            result[bone] = result[parent] * blendLocal(localA, localB, weight);
        } else result[bone] = blendLocal(from[bone], to[bone], weight);
        visited[bone] = 2;
    };
    for (std::size_t bone = 0; bone < count; ++bone) solve(bone);
    return result;
}
} // namespace viewer
