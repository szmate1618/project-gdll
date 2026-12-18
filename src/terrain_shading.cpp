#include "terrain_shading.hpp"

#include "renderer.hpp"
#include "shader_program.hpp"

#include <stdexcept>

namespace viewer {
namespace {
constexpr int textureUnit = 10; // The material page array uses a different texture target.
constexpr unsigned samplePeriod = 5; // Avoid locking to one phase of the 4-frame scenery refresh.
constexpr unsigned stillPeriod = 21;
constexpr float enterHalf = .20f, leaveHalf = .12f;
} // namespace

TerrainShading::TerrainShading(const std::filesystem::path& directory, const std::string& defines)
    : program(createShaderProgram(directory/"basic.vert", directory/"basic.frag",
                                  defines + "\n#define TERRAIN_UPSAMPLE")) {
    try {
        uniforms = BasicShaderUniforms(program);
    } catch (...) {
        glDeleteProgram(program);
        throw;
    }
    sampler_ = glGetUniformLocation(program, "uTerrainColor");
    scale_ = glGetUniformLocation(program, "uScreenTexel");
    GLint bits = 0;
    glGetQueryiv(GL_SAMPLES_PASSED, GL_QUERY_COUNTER_BITS, &bits);
    if (bits > 0) glGenQueries(1, &query_);
    glGenTextures(1, &texture_);
    glGenFramebuffers(1, &framebuffer_);
    glGenRenderbuffers(1, &depth_);
}

TerrainShading::~TerrainShading() {
    glDeleteProgram(program);
    if (query_) glDeleteQueries(1, &query_);
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &texture_);
    glDeleteRenderbuffers(1, &depth_);
}

void TerrainShading::beginFrame(const Camera& camera, int width, int height) {
    const glm::ivec2 viewport(width, height);
    const float distance = glm::distance(eye_, camera.position());
    const float alignment = glm::dot(direction_, camera.direction());
    // Measure against the last sampled camera. A stationary view can still
    // use an old result even after many frames queued during loading.
    moving_ = distance > .2f || alignment < .9999f;
    // Drop history on cuts, resolution changes or a gap in deferred shading.
    // Let an obsolete query finish without waiting for it.
    if (!eligible_ || viewport != viewport_ || distance > 8.f || alignment < .7071f) {
        half_ = false;
        coverage_ = -1.f;
        stale_ = pending_;
        age_ = stillPeriod;
    } else if (age_ < 1000) ++age_;
    viewport_ = viewport;
    eligible_ = false;
}

bool TerrainShading::chooseHalf(TerrainMaterial mode, SceneRenderStats& stats) {
    if (mode != TerrainMaterial::Adaptive) return mode == TerrainMaterial::Half;
    if (!query_) return false;
    eligible_ = true;
    // During steady rendering the measurement normally arrives 3–4 frames
    // later. Avoid polling the driver on every frame for an unfinished query.
    if (pending_ && (coverage_ < 0.f || age_ >= 3)) {
        GLint ready = 0;
        glGetQueryObjectiv(query_, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready) {
            pending_ = false;
            if (!stale_) {
                GLuint samples = 0;
                glGetQueryObjectuiv(query_, GL_QUERY_RESULT, &samples);
                coverage_ = float(samples) / (float(viewport_.x) * viewport_.y);
                stats.terrainQueryLag = int(age_);
                half_ = coverage_ >= (half_ ? leaveHalf : enterHalf);
            }
        }
    }
    stats.terrainCoverage = coverage_;
    return half_;
}

bool TerrainShading::beginCoverage(const Camera& camera) {
    if (!eligible_ || pending_ || age_ < (moving_ ? samplePeriod : stillPeriod)) return false;
    GLint external = 0;
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &external);
    if (external) return false;
    glBeginQuery(GL_SAMPLES_PASSED, query_);
    eye_ = camera.position();
    direction_ = camera.direction();
    pending_ = true;
    stale_ = false;
    age_ = 0;
    return true;
}

void TerrainShading::beginTarget() {
    const auto size = (viewport_ + 1) / 2;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, size.x, size.y);
    if (target_ != size) {
        glActiveTexture(GL_TEXTURE0 + textureUnit);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glActiveTexture(GL_TEXTURE0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
        glBindRenderbuffer(GL_RENDERBUFFER, depth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, size.x, size.y);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete half-resolution terrain framebuffer");
        target_ = size;
    }
    const GLfloat empty[4]{};
    glClearBufferfv(GL_COLOR, 0, empty);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void TerrainShading::bindColor() const {
    glActiveTexture(GL_TEXTURE0 + textureUnit);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(sampler_, textureUnit);
    glUniform2f(scale_, 1.f / viewport_.x, 1.f / viewport_.y);
}

} // namespace viewer
