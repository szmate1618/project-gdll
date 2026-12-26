#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {

// GLM stores columns. Only the right operand needs an exact (0,0,0,1)
// bottom row. Keep four lanes and the original accumulation order, including
// the full linear part for nonuniform scales, reflections and shear.
inline glm::mat4 affineProduct(const glm::mat4& left, const glm::mat4& right) {
    const auto linear = [&](int column) {
        const auto& v = right[column];
        return left[0] * v.x + left[1] * v.y + left[2] * v.z;
    };
    return {linear(0), linear(1), linear(2), linear(3) + left[3]};
}

// Build T * R directly. Scaling this result with glm::scale scales only
// the three basis columns, leaving the world-space translation intact.
inline glm::mat4 poseTransform(glm::vec3 position, const glm::quat& rotation) {
    auto result = glm::mat4_cast(rotation);
    result[3] = glm::vec4(position, 1);
    return result;
}

} // namespace viewer
