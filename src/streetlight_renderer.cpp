#include "streetlight_renderer.hpp"
#include "streetlight_layer.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
constexpr GLint fieldUnit = 7; // Material, animation, shadow and grass samplers occupy 0–6.
struct Vertex {
    glm::vec3 position;
    glm::vec3 local; // XY in [-1,1], Z selects the bulb instead of pavement.
    glm::vec2 timing; // Per-lamp phase and flicker flag, shared by both surfaces.
};
} // namespace

StreetlightRenderer::~StreetlightRenderer() {
    glDeleteTextures(1, &texture_);
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

StreetlightRenderer::StreetlightRenderer(const std::filesystem::path& poles, const std::filesystem::path& shaders) {
    std::vector<Streetlight> lamps;
    try {
        lamps = loadStreetlights(poles);
    } catch (const std::runtime_error& error) {
        std::cerr << "Streetlights skipped: " << error.what() << "\nRun tools/prepare_streetlights.py for this map.\n";
    }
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
    lamps_ = std::move(lamps);
    std::ifstream source(shaders / "streetlight.glsl");
    if (!source) throw std::runtime_error("Cannot open streetlight.glsl");
    source_.assign(std::istreambuf_iterator<char>(source), {});
    program_ = createShaderProgram(shaders / "streetlight.vert", shaders / "streetlight.frag", source_);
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

StreetlightProgram::StreetlightProgram(const StreetlightRenderer& lights, const std::filesystem::path& vertex,
                                       const std::filesystem::path& fragment, const std::string& defines)
    : program_(createShaderProgram(vertex, fragment, defines + "\n#define STREETLIGHT_RECEIVER 1\n" + lights.source_)),
      field_(glGetUniformLocation(program_, "uStreetField")),
      grid_(glGetUniformLocation(program_, "uStreetGrid")),
      eyeTime_(glGetUniformLocation(program_, "uStreetEyeTime")) {}

StreetlightProgram::~StreetlightProgram() { glDeleteProgram(program_); }

void StreetlightProgram::apply(const StreetlightRenderer& lights) const {
    glUniform1i(field_, fieldUnit);
    glUniform4fv(grid_, 1, glm::value_ptr(lights.grid_));
    glUniform4fv(eyeTime_, 1, glm::value_ptr(lights.eyeTime_));
}

StreetlightRenderer::Surface::Surface(const StreetlightRenderer& lights, const std::filesystem::path& shaders,
                                      bool wounds, bool actor, bool plain)
    : program(lights, shaders / "basic.vert", shaders / "basic.frag",
              std::string(wounds ? "" : "#define ZOMBIE_WOUNDS 0\n") +
              (actor ? "#define ACTOR_EYESIGHT 1" : "#define VEHICLE_BODY") +
              (plain ? "\n#define COSMETICS_OFF" : "")),
      uniforms(program.id()), eyesight(glGetUniformLocation(program.id(), "uActorEyesight")) {}

const StreetlightRenderer::Surface& StreetlightRenderer::surface(const std::filesystem::path& shaders,
                                                                bool wounds, bool actor, bool plain) {
    // Only the shared vehicle receiver needs a second finish variant.
    const auto first = actor ? 2 : (plain ? 4 : 0);
    auto& shader = surfaces_[first + (wounds ? 1 : 0)];
    if (!shader) shader = std::make_unique<Surface>(*this, shaders, wounds, actor, plain && !actor);
    return *shader;
}

StreetlightRenderer::Binding::Binding(StreetlightRenderer& lights) {
    glActiveTexture(GL_TEXTURE0 + fieldUnit);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &texture_);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler_);
    glBindSampler(fieldUnit, 0);
    if (!lights.texture_) {
        glGenTextures(1, &lights.texture_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, lights.texture_);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    } else glBindTexture(GL_TEXTURE_2D_ARRAY, lights.texture_);
    if (lights.upload_) {
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA32F, StreetlightField::size, StreetlightField::size,
                     2, 0, GL_RGBA, GL_FLOAT, lights.field_.pixels().data());
        lights.upload_ = false;
    }
    glActiveTexture(GL_TEXTURE0);
}

StreetlightRenderer::Binding::~Binding() {
    glActiveTexture(GL_TEXTURE0 + fieldUnit);
    glBindTexture(GL_TEXTURE_2D_ARRAY, GLuint(texture_));
    glBindSampler(fieldUnit, GLuint(sampler_));
    glActiveTexture(GL_TEXTURE0);
}

std::optional<Camera> StreetlightRenderer::warmupCamera(const Camera& start, const VisibilityIndex& vehicles) {
    if (lamps_.empty()) return std::nullopt;
    if (prepare(start.position(), 1.f, 0.)) return start;
    // A close car also exercises the wheel and glass draws. Look for one
    // within the light field using the same vehicle index as the camera.
    const Streetlight* fallback = &lamps_.front();
    Camera camera;
    std::vector<std::size_t> nearby;
    for (const auto& lamp : lamps_) {
        if (lamp.pool.empty()) continue;
        fallback = &lamp;
        if (!vehicles.size()) break;
        vehicles.query(VisibilityBounds{lamp.bulb - 24.f, lamp.bulb + 24.f}, nearby);
        if (nearby.empty()) continue;
        const auto& bounds = vehicles.bounds(nearby.front());
        const auto center = (bounds.minimum + bounds.maximum) * .5f;
        camera.setPosition(center + glm::vec3(0, 1, 6));
        return camera.aimed(center - camera.position());
    }
    camera.setPosition(fallback->bulb + glm::vec3(0, -4, 10));
    camera.setOrientation(-90, 0);
    return camera;
}

bool StreetlightRenderer::prepare(glm::vec3 eye, float brightness, double seconds) {
    if (!program_) return false;
    eyeTime_ = {eye, float(seconds)};
    if (field_.update(eye, index_, lamps_)) upload_ = true;
    grid_ = {field_.origin(), StreetlightField::samplesPerMeter, brightness};
    return field_.nearby(eye, lamps_);
}

void StreetlightRenderer::draw(const Camera& camera, const glm::mat4& view, const glm::mat4& projection,
                               const glm::mat4& projectionView, const Atmosphere& atmosphere) {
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
    glUniform1f(time_, eyeTime_.w);
    glUniform1f(brightness_, grid_.w);
    glUniform2f(haze_, atmosphere.startDistance, atmosphere.density);
    const auto& fog = atmosphere.groundFog;
    glUniform4f(fog_, fog.baseHeight, 1.f / glm::max(.001f, fog.height), fog.density, fog.startDistance);
    glMultiDrawArrays(GL_TRIANGLES, first_.data(), counts_.data(), GLsizei(first_.size()));
}

} // namespace viewer
