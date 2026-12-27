#pragma once

#include "basic_shader_uniforms.hpp"
#include <filesystem>
#include <glm/mat4x4.hpp>
#include <string>
#include <string_view>

namespace viewer {

// One compact surface per live opaque camera sample. Capture and the regular
// scene share depth. Lighting writes the scene color through a depth-free FBO.
class SurfaceBuffer {
public:
    explicit SurfaceBuffer(const std::filesystem::path& directory);
    ~SurfaceBuffer();
    SurfaceBuffer(const SurfaceBuffer&) = delete;
    SurfaceBuffer& operator=(const SurfaceBuffer&) = delete;

    struct Program {
        Program(const std::filesystem::path& directory, std::string_view definitions, bool fullscreen = false);
        ~Program();
        Program(const Program&) = delete;
        Program& operator=(const Program&) = delete;
        GLuint id;
        BasicShaderUniforms uniforms;
    };
    struct Materials {
        Materials(const std::filesystem::path& directory, const std::string& defines);
        Program town, terrain, buildings, vehicles, lighting;
        GLint surfaceSampler, depthSampler, ray, depthParams;
    };
    Materials detailed, plain;
    Program actors;
    GLint eyesight;

    GLuint resize(int width, int height, GLenum depthFormat, GLuint sharedDepth, GLuint sceneColor);
    void begin() const;
    void resolve(const Materials& materials, GLuint scene, const glm::mat4& view, const glm::mat4& projection,
                 bool reversed) const;

private:
    GLuint surfaces_ = 0, ownedDepth_ = 0, depth_ = 0;
    GLuint capture_ = 0, output_ = 0, vao_ = 0;
};

} // namespace viewer
