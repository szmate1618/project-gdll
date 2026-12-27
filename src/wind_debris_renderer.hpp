#pragma once

#include "ground_effect_grid.hpp"
#include "opengl.hpp"
#include <glm/glm.hpp>
#include <filesystem>
#include <optional>

namespace viewer {
class CollisionWorld;

// One cached outdoor path carries a small group of GPU-animated leaves and paper.
class WindDebrisRenderer {
public:
    WindDebrisRenderer(const std::filesystem::path& shaders, const CollisionWorld& world);
    ~WindDebrisRenderer();
    WindDebrisRenderer(const WindDebrisRenderer&) = delete;
    WindDebrisRenderer& operator=(const WindDebrisRenderer&) = delete;

    // Submit the first instanced draw on the initial scene target, before play.
    void prepareDraw();
    void draw(glm::vec3 eye, const glm::mat4& projectionView, glm::vec3 tint, double seconds, float opacity = 1.f);

private:
    struct Path {
        glm::vec4 center; // World x/z, height at the midpoint and random phase.
        glm::vec4 heights; // Two samples on either side of the midpoint.
        glm::vec4 slope; // Crosswind slopes and path displacement in x/z.
    };
    const CollisionWorld& world_;
    using Grid = GroundEffectGrid<Path, 5>;
    Grid grid_;
    GLsizei count_ = 0;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLint projectionView_, eyeTime_, tint_;

    std::optional<Path> place(glm::ivec2 cell) const;
    void updateCells(glm::ivec2 center);
    void drawPaths(GLsizei count, glm::vec3 eye, const glm::mat4& projectionView,
                   glm::vec3 tint, double seconds, float opacity) const;
};
} // namespace viewer
