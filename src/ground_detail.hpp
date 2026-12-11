#pragma once

#include "basic_shader_uniforms.hpp"
#include <glm/glm.hpp>
#include <array>
#include <filesystem>
#include <optional>
#include <vector>

namespace viewer {

// Values shared with basic.frag. Only the four named surfaces receive detail.
enum class GroundSurface { None, Grass, Asphalt, Dirt, Gravel, Water };

// GPU resources for nearby ground. The camera-local field is refreshed only
// after travelling several metres. No readback or per-patch scene objects.
struct GroundDetail {
    static constexpr int resolution = 512;
    static constexpr float side = 64.f;
    static constexpr int fieldUnit = 9; // 7 and 8 belong to streetlights and rain.
    std::array<GLuint,5> textures{};
    GLuint field = 0, framebuffer = 0, capture = 0, tufts = 0;
    GLuint rootsVao = 0, rootsBuffer = 0, tuftVao = 0;
    BasicShaderUniforms tuftUniforms;
    GLint captureCenter, captureModel, captureKind, captureTint, captureTextured;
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
};
} // namespace viewer
