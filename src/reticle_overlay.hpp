#pragma once

#include <filesystem>

#include "opengl.hpp"

#include "camera.hpp"

namespace viewer {

// A screen-space aiming aid drawn over the scene framebuffer. Normal view uses
// a compact crosshair; zoom modes add a circular scope and vignette.
class ReticleOverlay {
public:
    explicit ReticleOverlay(const std::filesystem::path& shaderDirectory);
    ~ReticleOverlay();
    ReticleOverlay(const ReticleOverlay&) = delete;
    ReticleOverlay& operator=(const ReticleOverlay&) = delete;
    void setClipping(bool enabled) { clip_ = enabled; }

    // Both components and radius use vertical NDC units, positive right/up.
    void draw(Camera::ViewMode mode, int width, int height, float inaccuracyRadius = 0,
              glm::vec2 center = {});

private:
    void release() noexcept;

    GLuint program_ = 0;
    GLuint vao_ = 0;
    bool clip_ = false;
    GLint modeLocation_ = -1;
    GLint aspectLocation_ = -1;
    GLint inaccuracyLocation_ = -1;
    GLint centerLocation_ = -1;
};

}  // namespace viewer
