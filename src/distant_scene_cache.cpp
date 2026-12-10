#include "distant_scene_cache.hpp"
#include "scene_depth.hpp"
#include "shader_program.hpp"
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
DistantSceneCache::DistantSceneCache(const std::filesystem::path& shaders) {
    try {
        program_ = createShaderProgram(shaders / "distant_cache.vert", shaders / "distant_cache.frag");
        transform_ = glGetUniformLocation(program_, "uTransform");
        glUseProgram(program_);
        glUniform1i(glGetUniformLocation(program_, "uColor"), 0);
        glGenVertexArrays(1, &vao_);
        glGenFramebuffers(1, &framebuffer_);
        glGenTextures(1, &color_);
        glGenRenderbuffers(1, &depth_);
    } catch (...) { release(); throw; }
}
DistantSceneCache::~DistantSceneCache() { release(); }
void DistantSceneCache::release() noexcept {
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &color_); glDeleteRenderbuffers(1, &depth_);
    glDeleteVertexArrays(1, &vao_); glDeleteProgram(program_);
}

bool DistantSceneCache::distant(const VisibilityBounds& bounds, glm::vec3 eye, float distance) {
    const auto delta = eye - glm::clamp(eye, bounds.minimum, bounds.maximum);
    return glm::dot(delta, delta) >= distance * distance;
}

void DistantSceneCache::resize(int width, int height) {
    if (width_ == width && height_ == height && reversedDepth_ == sceneReversedDepth) return;
    width_ = width; height_ = height;
    reversedDepth_ = sceneReversedDepth;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, color_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, reversedDepth_ ? GL_DEPTH_COMPONENT32F : GL_DEPTH_COMPONENT24,
                          width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Incomplete distant rectangle framebuffer");
    invalidate();
}

bool DistantSceneCache::reuse(const Camera& camera, const glm::mat4& projection, double seconds) const {
    const double age = seconds - refreshedAt_;
    if (!valid_ || age < 0 || glm::distance(camera.position(), origin_) > 20) return false;
    const bool due = age >= 1.0 / 15.0 - 1e-9;
    if (!adaptive_) return !due;
    if (age >= .2 - 1e-9) return false; // Bound stale lighting and foliage even at rest.
    // Measure displacement of the actual proxy, including parallax. Extend
    // slow views past 15 Hz deadlines, but refresh large turns immediately.
    const auto transform = projection * camera.view() * worldQuad_;
    const float limit = due ? 14.f : 64.f;
    for (float x : {-1.f, 1.f}) for (float y : {-1.f, 1.f}) {
        const auto corner = transform * glm::vec4(x, y, -1, 1);
        if (corner.w <= 0) return false;
        const auto shift = (glm::vec2(corner) / corner.w - glm::vec2(x, y)) * glm::vec2(width_, height_) * .5f;
        if (glm::dot(shift, shift) > limit * limit) return false;
    }
    return true;
}

void DistantSceneCache::update(const Camera& camera, const glm::mat4& projection, int width, int height, double seconds,
                             const std::function<void(const glm::mat4&, const glm::mat4&)>& draw) {
    resize(width, height);
    stats = {}; stats.active = true;
    if (reuse(camera, projection, seconds)) return;
    origin_ = camera.position(); refreshedAt_ = seconds;
    // A rectangle matches this camera's image at capture time. Thereafter its
    // four corners follow the current view, accepting gaps outside the image.
    worldQuad_ = glm::inverse(camera.view());
    worldQuad_[0] *= proxyDistance_ / projection[0][0];
    worldQuad_[1] *= proxyDistance_ / projection[1][1];
    worldQuad_[2] *= proxyDistance_;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDepthFunc(reversedDepth_ ? GL_GREATER : GL_LESS);
    glClearDepth(reversedDepth_ ? 0 : 1);
    // Opaque and masked texels write alpha one. Leave the live sky visible
    // between them, including along linearly filtered silhouette edges.
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    draw(camera.view(), projection);
    valid_ = true; stats.refreshed = true;
}

void DistantSceneCache::composite(const Camera& camera, const glm::mat4& projection) {
    const auto transform = projection * camera.view() * worldQuad_;
    glUseProgram(program_);
    glUniformMatrix4fv(transform_, 1, GL_FALSE, glm::value_ptr(transform));
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, color_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(vao_); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
} // namespace viewer
