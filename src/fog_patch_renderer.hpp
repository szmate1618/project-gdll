#pragma once

#include "opengl.hpp"
#include <glm/glm.hpp>
#include <array>
#include <filesystem>
#include <optional>

namespace viewer {
class CollisionWorld;

// Nearby world-space mist. Only newly entered cells need ground queries.
class FogPatchRenderer {
public:
    FogPatchRenderer(const std::filesystem::path& shaders, const CollisionWorld& world);
    ~FogPatchRenderer();
    FogPatchRenderer(const FogPatchRenderer&) = delete;
    FogPatchRenderer& operator=(const FogPatchRenderer&) = delete;

    void draw(glm::vec3 eye, const glm::mat4& projectionView, glm::vec3 color, double seconds);

private:
    struct Cell {
        glm::ivec2 position{0};
        std::optional<glm::vec4> patch; // Ground position and animation phase.
    };
    static constexpr int radius = 4;
    static constexpr int side = 2 * radius + 1;
    const CollisionWorld& world_;
    std::optional<glm::ivec2> center_;
    std::array<Cell, side * side> cells_;
    GLsizei count_ = 0;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0, noise_ = 0;
    GLint projectionView_ = -1, eyeTime_ = -1, color_ = -1;

    void updateCells(glm::ivec2 center);
};
} // namespace viewer
