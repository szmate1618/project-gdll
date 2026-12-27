#include "surface_buffer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>
#include <string>

namespace viewer {
namespace {
void allocate(GLuint texture, GLenum format, int width, int height) {
    glBindTexture(GL_TEXTURE_2D, texture);
    const bool depth = format != GL_RG32UI;
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0,
        depth ? GL_DEPTH_COMPONENT : GL_RG_INTEGER, depth ? GL_FLOAT : GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void attach(GLuint target, GLuint color, GLuint depth) {
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot configure the compact surface framebuffer");
}
}

SurfaceBuffer::Program::Program(const std::filesystem::path& directory, std::string_view definitions,
                                bool fullscreen) {
    std::string options = "#define ZOMBIE_WOUNDS 0\n#define TOWN_DAYLIGHT 1\n";
    options += fullscreen ? "#define SURFACE_RESOLVE\n" : "#define SURFACE_WRITE\n";
    options += definitions;
    id = createShaderProgram(directory / (fullscreen ? "ambient_occlusion.vert" : "basic.vert"),
                             directory / "basic.frag", options);
    try {
        uniforms = BasicShaderUniforms(id);
    } catch (...) {
        glDeleteProgram(id);
        throw;
    }
}

SurfaceBuffer::Program::~Program() { glDeleteProgram(id); }

SurfaceBuffer::Materials::Materials(const std::filesystem::path& directory, const std::string& defines)
    : town(directory, defines + "#define TOWN_GEOMETRY 1\n#define PACKED_BUILDINGS"),
      terrain(directory, defines + "#define TOWN_GEOMETRY 1\n#define OPAQUE_TERRAIN"),
      buildings(directory, defines + "#define TOWN_GEOMETRY 1\n#define PACKED_BUILDINGS\n#define TOWN_BUILDINGS"),
      vehicles(directory, defines + "#define VEHICLE_BODY"),
      lighting(directory, defines + "#define TOWN_GEOMETRY 1\n#define ACTOR_EYESIGHT 1", true) {
    surfaceSampler = glGetUniformLocation(lighting.id, "uSurface");
    depthSampler = glGetUniformLocation(lighting.id, "uSurfaceDepth");
    ray = glGetUniformLocation(lighting.id, "uViewRay");
    depthParams = glGetUniformLocation(lighting.id, "uDepthParams");
}

SurfaceBuffer::SurfaceBuffer(const std::filesystem::path& directory)
    : detailed(directory, ""), plain(directory, "#define COSMETICS_OFF\n"), actors(directory, "#define ACTOR_EYESIGHT 1") {
    eyesight = glGetUniformLocation(actors.id, "uActorEyesight");
    glGenTextures(1, &surfaces_);
    glGenFramebuffers(1, &capture_);
    glGenFramebuffers(1, &output_);
    glGenVertexArrays(1, &vao_);
}

SurfaceBuffer::~SurfaceBuffer() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteFramebuffers(1, &capture_);
    glDeleteFramebuffers(1, &output_);
    glDeleteTextures(1, &surfaces_);
    glDeleteTextures(1, &ownedDepth_);
}

GLuint SurfaceBuffer::resize(int width, int height, GLenum depthFormat, GLuint sharedDepth, GLuint sceneColor) {
    GLint previous;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    allocate(surfaces_, GL_RG32UI, width, height);
    if (sharedDepth) {
        glDeleteTextures(1, &ownedDepth_);
        ownedDepth_ = 0;
        depth_ = sharedDepth;
    } else {
        if (!ownedDepth_) glGenTextures(1, &ownedDepth_);
        allocate(ownedDepth_, depthFormat, width, height);
        depth_ = ownedDepth_;
    }
    glBindTexture(GL_TEXTURE_2D, previous);
    attach(capture_, surfaces_, depth_);
    attach(output_, sceneColor, 0);
    return depth_;
}

void SurfaceBuffer::begin() const {
    // The scene already cleared depth. Untouched samples are skipped by the
    // lighting pass, so the surface attachment never needs a separate clear.
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, capture_);
}

void SurfaceBuffer::resolve(const Materials& materials, GLuint scene, const glm::mat4& view,
                            const glm::mat4& projection, bool reversed) const {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, output_);
    glm::mat3 ray = glm::transpose(glm::mat3(view));
    ray[0] /= projection[0][0];
    ray[1] /= projection[1][1];
    ray[2] *= -1.f;
    glUniformMatrix3fv(materials.ray, 1, GL_FALSE, glm::value_ptr(ray));
    // Convert window depth back to positive view distance in either camera convention.
    const float offset = reversed ? projection[2][2] : (projection[2][2] - 1.f) * .5f;
    const float scale = reversed ? projection[3][2] : projection[3][2] * .5f;
    glUniform3f(materials.depthParams, offset, scale, reversed ? 0.f : 1.f);
    glUniform1i(materials.surfaceSampler, 1);
    glUniform1i(materials.depthSampler, 2);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, surfaces_);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, scene);
}
} // namespace viewer
