#include "wind_debris_renderer.hpp"
#include "collision_world.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstddef>
#include <string>

namespace viewer {
namespace {
constexpr float spacing = 4.5f;
constexpr int piecesPerPath = 3;
// Each tumbling piece is paired with a fading contact shadow in the same draw.
constexpr int instancesPerPath = 2 * piecesPerPath;
}

WindDebrisRenderer::WindDebrisRenderer(const std::filesystem::path& shaders, const CollisionWorld& world)
    : world_(world) {
    program_ = createShaderProgram(shaders / "wind_debris.vert", shaders / "wind_debris.frag",
        "#define PIECES_PER_PATH " + std::to_string(piecesPerPath));
    projectionView_ = glGetUniformLocation(program_, "uProjectionView");
    eyeTime_ = glGetUniformLocation(program_, "uEyeTime");
    tint_ = glGetUniformLocation(program_, "uTint");
    ParticleDrawState state;
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    const auto attribute = [](GLuint index, std::size_t offset) {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, 4, GL_FLOAT, GL_FALSE, sizeof(Path), reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(index, instancesPerPath);
    };
    attribute(0, offsetof(Path, center));
    attribute(1, offsetof(Path, heights));
    attribute(2, offsetof(Path, slope));
}

WindDebrisRenderer::~WindDebrisRenderer() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

std::optional<WindDebrisRenderer::Path> WindDebrisRenderer::place(glm::ivec2 cell) const {
    const auto seed = groundCellSeed(cell);
    if ((seed & 255u) < 52u) return std::nullopt;
    const glm::vec2 jitter((seed >> 8) & 255u, (seed >> 16) & 255u);
    const auto center = (glm::vec2(cell) + .1f + jitter * (.8f / 255.f)) * spacing;
    // Follow the direction of the traveling gust in basic.vert. Sample a
    // short run across the actual terrain instead of drifting on a flat plane.
    const auto wind = glm::normalize(glm::vec2(.155f, .071f));
    const glm::vec2 across(-wind.y, wind.x);
    const auto displacement = wind * 6.4f;
    std::array<float, 5> heights;
    glm::vec2 slope;
    for (int i = 0; i < 5; ++i) {
        const auto p = center + displacement * (.25f * i - .5f);
        const auto hit = world_.groundAt(p.x, p.y, -100000.f, 100000.f, true);
        if (!hit || hit->normal.y < .9f) return std::nullopt;
        if (i && std::abs(hit->height - heights[i - 1]) > .6f) return std::nullopt;
        if (world_.insideBuilding({p.x, hit->height, p.y}, .12f, 1.5f)) return std::nullopt;
        heights[i] = hit->height;
        if (i == 0 || i == 4)
            slope[i / 4] = -glm::dot(across, glm::vec2(hit->normal.x, hit->normal.z)) / hit->normal.y;
    }
    return Path{{center, heights[2], float(seed >> 8) / 16777216.f},
                {heights[0], heights[1], heights[3], heights[4]}, {slope, displacement}};
}

void WindDebrisRenderer::updateCells(glm::ivec2 center) {
    Grid::Instances paths;
    count_ = GLsizei(grid_.gather(center, paths, [&](glm::ivec2 position) { return place(position); }));
    if (!count_) return;
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, count_ * sizeof(Path), paths.data(), GL_DYNAMIC_DRAW);
}

void WindDebrisRenderer::prepareDraw() {
    // Some drivers defer shader work until the first draw. Zero opacity
    // clips the whole path in the vertex shader. Leave the terrain grid
    // untouched so the first gust samples the player's actual surroundings.
    if (count_) return;
    ParticleDrawState state;
    const Path path{};
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(path), &path, GL_DYNAMIC_DRAW);
    drawPaths(1, glm::vec3(0), glm::mat4(1), glm::vec3(1), 0, 0);
}

void WindDebrisRenderer::draw(glm::vec3 eye, const glm::mat4& projectionView, glm::vec3 tint, double seconds, float opacity) {
    const glm::ivec2 cell(glm::floor(glm::vec2(eye.x, eye.z) / spacing));
    const bool moved = !grid_.centeredAt(cell);
    if (!moved && !count_) return;
    ParticleDrawState state;
    if (moved) updateCells(cell);
    if (!count_) return;
    drawPaths(count_, eye, projectionView, tint, seconds, opacity);
}

void WindDebrisRenderer::drawPaths(GLsizei count, glm::vec3 eye, const glm::mat4& projectionView,
                                   glm::vec3 tint, double seconds, float opacity) const {
    glUseProgram(program_);
    glUniformMatrix4fv(projectionView_, 1, GL_FALSE, glm::value_ptr(projectionView));
    glUniform4f(eyeTime_, eye.x, eye.y, eye.z, float(seconds));
    glUniform4f(tint_, tint.r, tint.g, tint.b, opacity);
    glBindVertexArray(vao_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 6, count * instancesPerPath);
}
} // namespace viewer
