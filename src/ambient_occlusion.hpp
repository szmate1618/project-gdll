#pragma once

#include "opengl.hpp"
#include <glm/mat4x4.hpp>
#include <filesystem>

namespace viewer {

// Owns the sampleable scene depth and half-resolution occlusion targets only
// while enabled. The application pass shares the renderer's opaque color.
class AmbientOcclusion {
public:
    explicit AmbientOcclusion(const std::filesystem::path& shaders);
    ~AmbientOcclusion();
    AmbientOcclusion(const AmbientOcclusion&) = delete;
    AmbientOcclusion& operator=(const AmbientOcclusion&) = delete;

    void resize(int width, int height, GLenum depthFormat, GLuint sceneColor);
    GLuint depthTexture() const { return depth_; }
    void draw(const glm::mat4& projection, bool reversed, GLuint sceneFramebuffer) const;

private:
    GLuint estimate_ = 0, apply_ = 0, vao_ = 0;
    GLuint depth_ = 0, occlusion_ = 0, halfFramebuffer_ = 0, colorFramebuffer_ = 0;
    GLint projection_, depthCoefficients_, occlusionSampler_;
    int width_ = 0, height_ = 0, halfWidth_ = 0, halfHeight_ = 0;
};

} // namespace viewer
