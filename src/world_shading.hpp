#pragma once

#include "basic_shader_uniforms.hpp"
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace viewer {
class Camera;
class Renderer;
struct Model;

// Static material pages belong to a renderer and its immutable uploaded scene.
// The camera pass still owns coverage, depth, lighting, fog and shadows.
class WorldShadingCache {
public:
    WorldShadingCache(const Model& model, const std::filesystem::path& directory);
    ~WorldShadingCache();
    WorldShadingCache(const WorldShadingCache&) = delete;
    WorldShadingCache& operator=(const WorldShadingCache&) = delete;

    struct Program {
        Program(const std::filesystem::path& directory, const char* defines);
        ~Program();
        Program(const Program&) = delete;
        Program& operator=(const Program&) = delete;
        GLuint id;
        BasicShaderUniforms uniforms;
        GLint pages, plane, chart, ground;
    };
    Program buildings, terrain, town;
    std::vector<std::size_t> visibleWalls;
    void prepare(Renderer& renderer, const Camera& camera, const glm::mat4& projectionView, bool allowGround);
    void bind(const Program& program) const;
    void bindWall(std::size_t draw) const;
    void invalidateGround() { groundLayers_ = 0; }
    void discardPages();
    bool frameWall(Camera& camera) const;

private:
    static constexpr int wallCount = 4, groundCount = 2, resolution = 768;
    static constexpr float groundSide = 16.f;
    struct Face {
        glm::vec2 normal;
        float offset;
        glm::vec2 low, high; // tangent distance and elevation in metres
    };
    struct Page {
        std::size_t draw = 0, face = 0;
        glm::vec4 chart{0}; // origin and inverse extent
        std::uint64_t used = 0;
    };
    struct Candidate {
        Page page;
        float score = 0;
        int resident = -1;
    };
    void indexWalls(const Model& model);
    int selectWalls(Renderer& renderer, glm::vec3 eye, const glm::mat4& projectionView);
    int selectGround(glm::vec3 eye, float directionY);
    void fill(Renderer& renderer, int layer, glm::vec3 eye);
    void setWall(const Program& program, int layer) const;

    Program bake_;
    GLuint texture_ = 0, framebuffer_ = 0;
    std::vector<std::size_t> firstFace_;
    std::vector<Face> faces_;
    std::array<Page, wallCount> walls_{};
    std::uint64_t frame_ = 0;
    glm::vec3 center_{};
    int groundLayers_ = 0;
    bool lookingDown_ = false;
    std::vector<std::size_t> groundSources_;
};
} // namespace viewer
