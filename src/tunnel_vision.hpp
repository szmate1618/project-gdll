#pragma once

#include "opengl.hpp"

#include <filesystem>

namespace viewer {

// Current blood-loss damage uses 1 = 100%, independently of total health.
// Returns a radius in screen coordinates whose axes both span [-1,1]. The
// clear area inside the viewport shrinks linearly from 100% to 25%.
float tunnelVisionClearRadius(float bloodLoss);

// Darkens the current viewport with a central clear oval and feathered edges.
// Owns only a shader and empty VAO; it needs no scene copy or depth texture.
class TunnelVisionRenderer {
public:
    explicit TunnelVisionRenderer(const std::filesystem::path& shaderDirectory);
    ~TunnelVisionRenderer();
    TunnelVisionRenderer(const TunnelVisionRenderer&) = delete;
    TunnelVisionRenderer& operator=(const TunnelVisionRenderer&) = delete;

    // Clear radius comes from tunnelVisionClearRadius(). Restores every GL
    // state changed by the draw.
    void draw(float clearRadius);

private:
    GLuint program_ = 0, vao_ = 0;
    GLint clearRadiusLocation_ = -1;
};

} // namespace viewer
