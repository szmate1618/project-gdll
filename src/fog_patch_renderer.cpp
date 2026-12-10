#include "fog_patch_renderer.hpp"
#include "collision_world.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include <glm/gtc/noise.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <array>
#include <optional>

namespace viewer {
namespace {
constexpr float spacing = 18.f;
constexpr int resolution = 64;

std::optional<glm::vec4> placePatch(const CollisionWorld& world, glm::ivec2 cell) {
    const auto seed = groundCellSeed(cell);
    if ((seed & 255u) < 92u) return std::nullopt;
    const glm::vec2 jitter((seed >> 8) & 255u, (seed >> 16) & 255u);
    const auto p = (glm::vec2(cell) + .18f + jitter * (.64f / 255.f)) * spacing;
    const auto ground = world.groundAt(p.x, p.y, -100000.f, 100000.f, true);
    if (!ground) return std::nullopt;
    const glm::vec3 base(p.x, ground->height, p.y);
    if (world.insideBuilding(base, .15f, 1.5f)) return std::nullopt;
    return glm::vec4(base, float(seed >> 24) * (6.2831853f / 256.f));
}
} // namespace

FogPatchRenderer::FogPatchRenderer(const std::filesystem::path& shaders, const CollisionWorld& world)
    : world_(world) {
    program_ = createShaderProgram(shaders / "fog_patch.vert", shaders / "fog_patch.frag");
    projectionView_ = glGetUniformLocation(program_, "uProjectionView");
    eyeTime_ = glGetUniformLocation(program_, "uEyeTime");
    color_ = glGetUniformLocation(program_, "uColor");
    ParticleDrawState state;
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), nullptr);
    glVertexAttribDivisor(0, 1);

    // Bake a seamless multi-scale noise tile once. Two scrolling samples give
    // the patches changing outlines without evaluating noise per fragment.
    std::array<GLubyte, resolution * resolution> noise;
    for (int y = 0; y < resolution; ++y) {
        for (int x = 0; x < resolution; ++x) {
            const auto uv = glm::vec2(x, y) / float(resolution);
            const float n = glm::perlin(uv * 5.f, glm::vec2(5)) +
                            .5f * glm::perlin(uv * 11.f, glm::vec2(11)) +
                            .25f * glm::perlin(uv * 23.f, glm::vec2(23));
            noise[y * resolution + x] = GLubyte(glm::clamp(.5f + .56f * n, 0.f, 1.f) * 255.f);
        }
    }
    glGenTextures(1, &noise_);
    glBindTexture(GL_TEXTURE_2D, noise_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, resolution, resolution, 0, GL_RED, GL_UNSIGNED_BYTE, noise.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

FogPatchRenderer::~FogPatchRenderer() {
    glDeleteTextures(1, &noise_);
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void FogPatchRenderer::updateCells(glm::ivec2 center) {
    Grid::Instances patches;
    count_ = GLsizei(grid_.gather(center, patches, [&](glm::ivec2 position) { return placePatch(world_, position); }));
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, count_ * sizeof(glm::vec4), patches.data(), GL_DYNAMIC_DRAW);
}

void FogPatchRenderer::draw(glm::vec3 eye, const glm::mat4& projectionView, glm::vec3 color, double seconds, float opacity) {
    const glm::ivec2 cell(glm::floor(glm::vec2(eye.x, eye.z) / spacing));
    const bool moved = !grid_.centeredAt(cell);
    if (!moved && !count_) return;
    ParticleDrawState state;
    if (moved) updateCells(cell);
    if (!count_) return;
    glUseProgram(program_);
    glUniformMatrix4fv(projectionView_, 1, GL_FALSE, glm::value_ptr(projectionView));
    glUniform4f(eyeTime_, eye.x, eye.y, eye.z, float(seconds));
    glUniform4f(color_, color.r, color.g, color.b, opacity);
    glBindTexture(GL_TEXTURE_2D, noise_);
    glBindVertexArray(vao_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count_);
}
} // namespace viewer
