#pragma once

#include "basic_shader_uniforms.hpp"
#include <glm/glm.hpp>

#include <filesystem>
#include <string>

namespace viewer {
class Camera;
struct SceneRenderStats;
enum class TerrainMaterial;

// Only colour is downsampled. The main camera keeps the original terrain
// geometry and depth, including where roads, water and vegetation meet it.
class TerrainShading {
public:
    TerrainShading(const std::filesystem::path& directory, const std::string& defines);
    ~TerrainShading();
    TerrainShading(const TerrainShading&) = delete;
    TerrainShading& operator=(const TerrainShading&) = delete;

    void beginFrame(const Camera& camera, int width, int height);
    bool chooseHalf(TerrainMaterial mode, SceneRenderStats& stats);
    bool beginCoverage(const Camera& camera);

    void beginTarget();
    void bindColor() const;
    GLuint program;
    BasicShaderUniforms uniforms;

private:
    GLuint framebuffer_ = 0, texture_ = 0, depth_ = 0;
    glm::ivec2 viewport_{0}, target_{0};
    GLint sampler_, scale_;

    // One asynchronous count of visible full-resolution samples at a time.
    GLuint query_ = 0;
    bool pending_ = false, stale_ = false, eligible_ = false, half_ = false;
    bool moving_ = false;
    float coverage_ = -1.f;
    unsigned age_ = 0;
    glm::vec3 eye_{0}, direction_{0};
};
} // namespace viewer
