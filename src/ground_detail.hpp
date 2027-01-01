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
    static constexpr int grassUnit = 18; // After building normals and canopy lighting.
    std::array<GLuint,5> textures{};
    GLuint field = 0, framebuffer = 0, capture = 0, grassViews = 0;
    GLuint edges = 0, edgeFramebuffer = 0, edgeProgram = 0;
    GLuint gravel = 0, foundation = 0, patternProgram = 0;
    GLuint rootsVao = 0, rootsBuffer = 0;
    GLint captureCenter, captureModel, captureKind;
    std::optional<glm::vec3> center;
    bool nearbyTerrain = false;
    std::vector<glm::vec3> roots; // X/Z and soil radius in metres.
    GroundDetail() = default;
    GroundDetail(const GroundDetail&) = delete;
    GroundDetail& operator=(const GroundDetail&) = delete;
    ~GroundDetail();
    void init(const std::filesystem::path& directory);
    void uploadTexture(GroundSurface surface, const std::filesystem::path& directory);
    void bindField(const BasicShaderUniforms& uniforms) const;
    void updateEdges();
};
} // namespace viewer
