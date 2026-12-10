#pragma once

#include "ground_effect_grid.hpp"
#include "opengl.hpp"
#include <glm/glm.hpp>
#include <filesystem>

namespace viewer {
class CollisionWorld;

// Nearby world-space mist. Only newly entered cells need ground queries.
class FogPatchRenderer {
public:
    FogPatchRenderer(const std::filesystem::path& shaders, const CollisionWorld& world);
    ~FogPatchRenderer();
    FogPatchRenderer(const FogPatchRenderer&) = delete;
    FogPatchRenderer& operator=(const FogPatchRenderer&) = delete;

    void draw(glm::vec3 eye, const glm::mat4& projectionView, glm::vec3 color, double seconds, float opacity = 1.f);

private:
    const CollisionWorld& world_;
    using Grid = GroundEffectGrid<glm::vec4, 4>;
    Grid grid_;
    GLsizei count_ = 0;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0, noise_ = 0;
    GLint projectionView_ = -1, eyeTime_ = -1, color_ = -1;

    void updateCells(glm::ivec2 center);
};
} // namespace viewer
