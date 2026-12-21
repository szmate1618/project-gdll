#include "zombie_bounds.hpp"

#include <limits>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#endif

namespace viewer {

VisibilityBounds emptyZombieBounds() {
    return {glm::vec3(std::numeric_limits<float>::max()),
            glm::vec3(std::numeric_limits<float>::lowest())};
}

void includeZombieBounds(VisibilityBounds& target, const VisibilityBounds& other) {
    target.minimum = glm::min(target.minimum, other.minimum);
    target.maximum = glm::max(target.maximum, other.maximum);
}

void includeZombieGeometryBounds(const AnimatedModel& asset, VisibilityBounds& animation,
                                VisibilityBounds& bind) {
    const auto includeBind = [&](const glm::vec3& position) {
        bind.minimum = glm::min(bind.minimum, position);
        bind.maximum = glm::max(bind.maximum, position);
    };
    for (const auto& primitive : asset.model.primitives)
        for (const auto& vertex : primitive.vertices) includeBind(vertex.position);
    for (const auto& primitive : asset.animation)
        for (const auto& position : primitive.bindPositions) includeBind(position);
    if (asset.bakedBounds) includeZombieBounds(animation, *asset.bakedBounds);
    else
        for (const auto& primitive : asset.animation)
            for (const auto& vertex : primitive.frames) {
                animation.minimum = glm::min(animation.minimum, glm::vec3(vertex.position));
                animation.maximum = glm::max(animation.maximum, glm::vec3(vertex.position));
            }
}

void releaseZombieAnimationVertices(AnimatedModel& asset) {
    if (!asset.bakedBounds) {
        auto animation = emptyZombieBounds(), bind = emptyZombieBounds();
        includeZombieGeometryBounds(asset, animation, bind);
        asset.bakedBounds = animation;
    }
    for (auto& primitive : asset.animation)
        std::vector<AnimationVertex>().swap(primitive.frames);
}

VisibilityBounds transformedZombieBounds(const VisibilityBounds& bounds, const glm::mat4& transform) {
    const auto mid = (bounds.minimum + bounds.maximum) * .5f;
    const auto half = (bounds.maximum - bounds.minimum) * .5f;
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    // Each column holds all three output axes. Match GLM's pairwise
    // matrix product and the scalar extent sum, including their rounding.
    const auto x = _mm_loadu_ps(&transform[0].x);
    const auto y = _mm_loadu_ps(&transform[1].x);
    const auto z = _mm_loadu_ps(&transform[2].x);
    const auto translation = _mm_loadu_ps(&transform[3].x);
    const auto xy = _mm_add_ps(_mm_mul_ps(x, _mm_set1_ps(mid.x)), _mm_mul_ps(y, _mm_set1_ps(mid.y)));
    const auto center = _mm_add_ps(xy, _mm_add_ps(_mm_mul_ps(z, _mm_set1_ps(mid.z)), translation));
    const auto sign = _mm_set1_ps(-0.0f);
    const auto ex = _mm_mul_ps(_mm_andnot_ps(sign, x), _mm_set1_ps(half.x));
    const auto ey = _mm_mul_ps(_mm_andnot_ps(sign, y), _mm_set1_ps(half.y));
    const auto ez = _mm_mul_ps(_mm_andnot_ps(sign, z), _mm_set1_ps(half.z));
    const auto extent = _mm_add_ps(_mm_add_ps(ex, ey), ez);
    glm::vec4 lo, hi;
    _mm_storeu_ps(&lo.x, _mm_sub_ps(center, extent));
    _mm_storeu_ps(&hi.x, _mm_add_ps(center, extent));
    return {glm::vec3(lo), glm::vec3(hi)};
#else
    const auto center = glm::vec3(transform * glm::vec4(mid, 1));
    const auto extent = glm::abs(glm::vec3(transform[0])) * half.x +
                        glm::abs(glm::vec3(transform[1])) * half.y +
                        glm::abs(glm::vec3(transform[2])) * half.z;
    return {center - extent, center + extent};
#endif
}

} // namespace viewer
