#pragma once

#include "camera.hpp"
#include "opengl.hpp"
#include "visibility.hpp"
#include <cstddef>
#include <filesystem>
#include <functional>

namespace viewer {

struct DistantCacheStats {
    bool active = false, refreshed = false;
    bool expanded = false; // The capture and foreground need independent visibility.
    std::size_t drawCalls = 0;
    unsigned covered = 0, hiddenNodes = 0, hiddenRanges = 0;
    bool bypass = false;
    std::size_t atlasGroups = 0, atlasUpdates = 0, atlasFallbacks = 0;
};

// One color capture on a rectangle at the selected proxy depth.
// Wide captures refresh before the live view outgrows their coverage.
// The rectangle is a background:
// depth is used only while capturing, never sampled or published to the scene.
// Capture depth follows the active scene convention.
// Owns GL objects; destroy while its creating context is current.
class DistantSceneCache {
public:
    explicit DistantSceneCache(const std::filesystem::path& shaders);
    ~DistantSceneCache();
    DistantSceneCache(const DistantSceneCache&) = delete;
    DistantSceneCache& operator=(const DistantSceneCache&) = delete;
    void invalidate();
    void setAdaptive(bool enabled) { if (adaptive_ != enabled) { adaptive_ = enabled; invalidate(); } }
    void allowPrediction(bool enabled);
    void setDistance(float meters) { if (meters != proxyDistance_) { proxyDistance_ = meters; invalidate(); } }
    // Keep projection conventional for rectangle/culling calculations. The draw
    // callback supplies the GPU projection matching the active scene depth.
    void update(const Camera& camera, const glm::mat4& projection, int width, int height, double seconds,
                const std::function<void(const glm::mat4&, const glm::mat4&)>& draw);
    // The background pass sets depth to the clear value and disables culling.
    void composite(const Camera& camera, const glm::mat4& projection);
    glm::vec3 origin() const { return origin_; }
    DistantCacheStats stats;
    static bool distant(const VisibilityBounds& bounds, glm::vec3 eye, float distance);

private:
    void release() noexcept;
    void resize(int width, int height);
    bool reuse(const Camera& camera, const glm::mat4& projection, double seconds) const;
    bool trackTurn(const Camera& camera, double seconds);
    Camera predict(const Camera& camera, const glm::mat4& projection, const glm::mat4& captureProjection) const;
    glm::vec2 lastAngles_{}, lastStep_{}, angularVelocity_{};
    glm::vec3 previousEye_{};
    double previousSeconds_ = -1;
    bool predictionAllowed_ = false, fastTravel_ = false, expanded_ = false;
    GLuint framebuffer_ = 0, color_ = 0, depth_ = 0, program_ = 0, vao_ = 0;
    GLint transform_ = -1, uvScale_ = -1;
    int width_ = 0, height_ = 0;
    int targetWidth_ = 0, targetHeight_ = 0;
    bool marginChecked_ = false;
    bool valid_ = false, reversedDepth_ = false, adaptive_ = false;
    float proxyDistance_ = 1000;
    double refreshedAt_ = 0;
    glm::vec3 origin_{0};
    glm::mat4 worldQuad_{1};
};
} // namespace viewer
