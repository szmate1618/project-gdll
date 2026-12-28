#pragma once
#include "scene_depth.hpp"
#include <cstddef>
#include <glm/glm.hpp>

namespace viewer {

// A stationary view can reuse exact vegetation depth. At this distance
// even a small camera translation would expose holes in a reprojected card.
class VegetationCache {
public:
    VegetationCache(int radius, bool foliageDepth) : distance(float(radius)), foliageDepth_(foliageDepth) {}
    ~VegetationCache();
    VegetationCache(const VegetationCache&) = delete;
    VegetationCache& operator=(const VegetationCache&) = delete;
    enum class Action { Live, Capture, Reuse };
    Action update(const glm::mat4& projectionView, glm::vec4 background, int width, int height,
                  SceneDepthMode mode, double seconds, std::size_t previousTrees, bool windy);
    void transfer(GLuint scene, bool capture);
    void invalidate() { ready_ = stable_ = false; }
    const float distance;
private:
    const bool foliageDepth_;
    GLuint framebuffer_ = 0, color_ = 0, depth_ = 0, foliage_ = 0;
    int width_ = 0, height_ = 0;
    SceneDepthMode mode_{};
    glm::mat4 projectionView_{};
    glm::vec4 background_{}; // Origin and radius of the wide cache, or zero.
    bool ready_ = false, stable_ = false, needsStorage_ = true;
    double capturedAt_ = 0;
};
} // namespace viewer
