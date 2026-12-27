#pragma once

#include "atmosphere.hpp"
#include "basic_shader_uniforms.hpp"
#include "camera.hpp"
#include "opengl.hpp"
#include "streetlight_field.hpp"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace viewer {

class StreetlightRenderer;

// Opt-in program variant. The ordinary shaders and instance layouts stay unchanged.
class StreetlightProgram {
public:
    StreetlightProgram(const StreetlightRenderer& lights, const std::filesystem::path& vertex,
                       const std::filesystem::path& fragment, const std::string& defines = {});
    ~StreetlightProgram();
    StreetlightProgram(const StreetlightProgram&) = delete;
    StreetlightProgram& operator=(const StreetlightProgram&) = delete;
    GLuint id() const { return program_; }
    void apply(const StreetlightRenderer& lights) const;

private:
    GLuint program_;
    GLint field_, grid_, eyeTime_;
};

// The bulb, ground patch and moving objects use one clock.
class StreetlightRenderer {
public:
    StreetlightRenderer(const std::filesystem::path& poles, const std::filesystem::path& shaders);
    ~StreetlightRenderer();
    StreetlightRenderer(const StreetlightRenderer&) = delete;
    StreetlightRenderer& operator=(const StreetlightRenderer&) = delete;

    class Binding {
    public:
        explicit Binding(StreetlightRenderer& lights);
        ~Binding();
        Binding(const Binding&) = delete;
        Binding& operator=(const Binding&) = delete;
    private:
        GLint texture_, sampler_;
    };
    bool prepare(glm::vec3 eye, float brightness, double seconds);
    // Prefer the starting view. Away from the lamps, choose a real light
    // so the hidden draws exercise the field texture and a visible bulb.
    std::optional<Camera> warmupCamera(const Camera& start, const VisibilityIndex& vehicles);
    void draw(const Camera& camera, const glm::mat4& view, const glm::mat4& projection,
              const glm::mat4& projectionView, const Atmosphere& atmosphere);
    struct Surface {
        StreetlightProgram program;
        BasicShaderUniforms uniforms;
        GLint eyesight;
        Surface(const StreetlightRenderer& lights, const std::filesystem::path& shaders, bool wounds, bool actor, bool plain);
    };
    const Surface& surface(const std::filesystem::path& shaders, bool wounds, bool actor, bool plain);

private:
    friend class StreetlightProgram;
    struct Range { GLint first; GLsizei count; };
    VisibilityIndex index_;
    std::vector<Range> ranges_;
    std::vector<std::size_t> visible_;
    std::vector<GLint> first_;
    std::vector<GLsizei> counts_;
    GLuint vao_ = 0, buffer_ = 0, program_ = 0;
    GLint view_, projection_, time_, brightness_, haze_, fog_;
    std::string source_;
    std::vector<Streetlight> lamps_;
    StreetlightField field_;
    GLuint texture_ = 0;
    bool upload_ = false;
    glm::vec4 eyeTime_{0}, grid_{0};
    std::array<std::unique_ptr<Surface>, 6> surfaces_;
};

} // namespace viewer
