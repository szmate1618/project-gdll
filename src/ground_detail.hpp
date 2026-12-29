#pragma once

#include "basic_shader_uniforms.hpp"
#include "ground_texture.hpp"
#include <glm/glm.hpp>
#include <array>
#include <filesystem>
#include <optional>
#include <vector>

namespace viewer {

// GPU resources for nearby ground. The camera-local field is refreshed only
// after travelling several metres. No readback or per-patch scene objects.
struct GroundDetail {
    static constexpr int resolution = 512;
    static constexpr float side = 64.f;
    static constexpr int fieldUnit = 9; // 7 and 8 belong to streetlights and rain.
    static constexpr int edgesUnit = 13, gravelUnit = 14, foundationUnit = 15; // After vehicle finishes.
    std::array<GLuint,5> textures{};
    GLuint field = 0, framebuffer = 0, capture = 0, tufts = 0;
    GLuint edges = 0, edgeFramebuffer = 0, edgeProgram = 0;
    GLuint vergeRoots = 0, vergeFramebuffer = 0, vergeProgram = 0;
    GLint vergeOrigin = -1, vergeSampler = -1;
    GLint crateCount = -1, crateBases = -1;
    GLuint gravel = 0, foundation = 0, patternProgram = 0;
    GLuint rootsVao = 0, rootsBuffer = 0, tuftVao = 0, tuftBuffer = 0;
    GLsizei tuftCount = 0;
    BasicShaderUniforms tuftUniforms;
    GLint captureCenter, captureModel, captureKind, captureTint, captureTextured;
    std::optional<glm::vec3> center;
    bool nearbyTerrain = false;
    bool nearbyEdges = false;
    std::vector<glm::vec3> roots; // X/Z and soil radius in metres.
    GroundDetail() = default;
    GroundDetail(const GroundDetail&) = delete;
    GroundDetail& operator=(const GroundDetail&) = delete;
    ~GroundDetail();
    void init(const std::filesystem::path& directory);
    void uploadTexture(GroundSurface surface, const std::filesystem::path& directory);
    void bindField(const BasicShaderUniforms& uniforms) const;
    void updateEdges(glm::vec3 origin);
    void drawTufts(const std::vector<glm::vec4>& bases) const;
private:
    void initTufts(const std::filesystem::path& directory);
};
} // namespace viewer
