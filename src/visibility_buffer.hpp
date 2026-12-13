#pragma once

#include "basic_shader_uniforms.hpp"

#include <filesystem>
#include <glm/mat4x4.hpp>
#include <memory>

namespace viewer {

// The early crowd draws into the camera's real depth attachment. Each winning
// pixel references a triangle in the post-animation transform feedback stream.
class VisibilityBuffer {
public:
    VisibilityBuffer(const std::filesystem::path& shaders, GLuint captureProgram);
    ~VisibilityBuffer();
    VisibilityBuffer(const VisibilityBuffer&) = delete;
    VisibilityBuffer& operator=(const VisibilityBuffer&) = delete;

    bool fits(std::size_t triangles) const { return triangles && triangles <= limit_; }
    void begin(int width, int height, std::size_t triangles);
    void drawRange(GLsizei triangles, GLsizei instances);
    void end(GLuint sceneColor);
    void resolve(const glm::mat4& view, const glm::mat4& projection);

    GLuint resolveProgram = 0;
    GLuint palette = 0; // Borrowed from a zombie model.
    BasicShaderUniforms resolveUniforms;

private:
    GLuint ids_ = 0, stream_ = 0, records_ = 0, vao_ = 0;
    GLint range_ = -1, visibility_ = -1, recordsSampler_ = -1, viewRay_ = -1;
    int width_ = 0, height_ = 0;
    std::size_t limit_ = 0, capacity_ = 0;
    GLuint first_ = 0;
};

// Use the same eligibility checks and draw lists for the triangle-ID trial
// and its single-pass, opaque-only forward comparison.
class OpaqueCrowdPass {
public:
    OpaqueCrowdPass(const std::filesystem::path& shaders, bool triangleIds);
    ~OpaqueCrowdPass();
    OpaqueCrowdPass(const OpaqueCrowdPass&) = delete;
    OpaqueCrowdPass& operator=(const OpaqueCrowdPass&) = delete;

    GLuint program = 0;
    BasicShaderUniforms uniforms;
    GLint eyesight = -1;
    std::unique_ptr<VisibilityBuffer> visibility;
};

} // namespace viewer
