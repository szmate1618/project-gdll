#include "streetlight_renderer.hpp"
#include "streetlight_layer.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
struct Vertex {
    glm::vec3 position;
    glm::vec3 local; // XY in [-1,1], Z selects the bulb instead of pavement.
    glm::vec2 timing; // Per-lamp phase and flicker flag, shared by both surfaces.
};
} // namespace

StreetlightRenderer::~StreetlightRenderer() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void StreetlightRenderer::initialize(const std::filesystem::path& shaders) {
    std::vector<Streetlight> lamps;
    try {
        lamps = loadStreetlights(pending_);
    } catch (const std::runtime_error& error) {
        std::cerr << "Streetlights skipped: " << error.what() << "\nRun tools/prepare_streetlights.py for this map.\n";
    }
    pending_.clear();
    if (lamps.empty()) return;
    std::vector<Vertex> vertices;
    std::vector<VisibilityBounds> bounds;
    constexpr glm::vec2 corners[]{{-1,-1}, {1,-1}, {1,1}, {-1,-1}, {1,1}, {-1,1}};
    for (const auto& lamp : lamps) {
        if (vertices.size() + lamp.pool.size() + 6 > std::size_t(std::numeric_limits<GLint>::max()))
            throw std::length_error("Streetlight geometry exceeds OpenGL limits");
        ranges_.push_back({GLint(vertices.size()), GLsizei(lamp.pool.size() + 6)});
        const glm::vec2 timing(lamp.phase, lamp.flicker ? 1.f : 0.f);
        // Enclose a rotating 3.2 m square, even with camera roll.
        VisibilityBounds box{lamp.bulb - 2.3f, lamp.bulb + 2.3f};
        for (const auto corner : corners) vertices.push_back({lamp.bulb, {corner, 1}, timing});
        for (const auto p : lamp.pool) {
            const auto uv = (glm::vec2(p.x, p.z) - lamp.center) / lamp.radius;
            vertices.push_back({p, {uv, 0}, timing});
            box.minimum = glm::min(box.minimum, p);
            box.maximum = glm::max(box.maximum, p);
        }
        bounds.push_back(box);
    }
    index_ = VisibilityIndex(bounds);
    first_.reserve(lamps.size());
    counts_.reserve(lamps.size());
    program_ = createShaderProgram(shaders / "streetlight.vert", shaders / "streetlight.frag");
    view_ = glGetUniformLocation(program_, "uView");
    projection_ = glGetUniformLocation(program_, "uProjection");
    time_ = glGetUniformLocation(program_, "uTime");
    brightness_ = glGetUniformLocation(program_, "uBrightness");
    haze_ = glGetUniformLocation(program_, "uHaze");
    fog_ = glGetUniformLocation(program_, "uFog");
    ParticleDrawState state;
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, local)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, timing)));
}

void StreetlightRenderer::draw(const std::filesystem::path& shaders, const Camera& camera, const glm::mat4& view,
                               const glm::mat4& projection, const glm::mat4& projectionView,
                               const Atmosphere& atmosphere, float brightness, double seconds) {
    if (!pending_.empty()) initialize(shaders);
    if (!program_) return;
    const auto eye = camera.position();
    const HorizontalVisibilityRange range{{eye.x, eye.z}, 150.f};
    index_.query(projectionView, visible_, &range);
    if (visible_.empty()) return;
    first_.clear();
    counts_.clear();
    for (const auto id : visible_) {
        first_.push_back(ranges_[id].first);
        counts_.push_back(ranges_[id].count);
    }
    ParticleDrawState state;
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    glUniformMatrix4fv(view_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projection_, 1, GL_FALSE, glm::value_ptr(projection));
    glUniform1f(time_, float(seconds));
    glUniform1f(brightness_, brightness);
    glUniform2f(haze_, atmosphere.startDistance, atmosphere.density);
    const auto& fog = atmosphere.groundFog;
    glUniform4f(fog_, fog.baseHeight, 1.f / glm::max(.001f, fog.height), fog.density, fog.startDistance);
    glMultiDrawArrays(GL_TRIANGLES, first_.data(), counts_.data(), GLsizei(first_.size()));
}

} // namespace viewer
