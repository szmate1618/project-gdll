#include "distant_scene_cache.hpp"
#include "scene_depth.hpp"
#include "shader_program.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
glm::mat4 proxyPlane(const Camera& camera, const glm::mat4& projection, float distance) {
    auto world = glm::inverse(camera.view());
    world[0] *= distance / projection[0][0];
    world[1] *= distance / projection[1][1];
    world[2] *= distance;
    return world;
}

// Invert the projected rectangle at local z = -1. Require each current
// viewport corner to land inside the capture, with half a texel for filtering.
bool coversView(const glm::mat4& current, const glm::mat4& plane, int width, int height) {
    const auto clip = current * plane;
    const auto xyw = [](glm::vec4 v) { return glm::vec3(v.x, v.y, v.w); };
    const auto inverse = glm::inverse(glm::mat3(xyw(clip[0]), xyw(clip[1]), xyw(clip[3] - clip[2])));
    for (float x : {-1.f, 1.f}) for (float y : {-1.f, 1.f}) {
        const auto uv = inverse * glm::vec3(x, y, 1);
        if (!(uv.z > 0 && std::abs(uv.x) < uv.z * (1.f - 1.f / width) &&
                          std::abs(uv.y) < uv.z * (1.f - 1.f / height))) return false;
    }
    return true;
}
} // namespace

DistantSceneCache::DistantSceneCache(const std::filesystem::path& shaders) {
    try {
        program_ = createShaderProgram(shaders / "distant_cache.vert", shaders / "distant_cache.frag");
        transform_ = glGetUniformLocation(program_, "uTransform");
        uvScale_ = glGetUniformLocation(program_, "uUsed");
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

void DistantSceneCache::invalidate() {
    valid_ = false;
    previousSeconds_ = -1;
    lastStep_ = {};
    fastTravel_ = false;
}

void DistantSceneCache::allowPrediction(bool enabled) {
    if (predictionAllowed_ == enabled) return;
    predictionAllowed_ = enabled;
    invalidate();
}

void DistantSceneCache::resize(int width, int height) {
    // Keep the larger allocation when entering restricted views. Ordinary
    // captures use the lower-left screen-sized portion at full pixel density.
    const bool reserve = adaptive_ && predictionAllowed_;
    if (width_ == width && height_ == height && reversedDepth_ == sceneReversedDepth &&
        (!reserve || marginChecked_)) return;
    width_ = targetWidth_ = width;
    height_ = targetHeight_ = height;
    marginChecked_ = reserve;
    if (reserve) {
        // A valid scene size can be too large once widened. Fall back to
        // ordinary captures on such devices without retrying every frame.
        GLint texture, depth, viewport[2];
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texture);
        glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &depth);
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewport);
        const int wide = int(std::lround(width * 1.125));
        const int tall = int(std::lround(height * 1.10));
        if (wide <= std::min({texture, depth, viewport[0]}) && tall <= std::min({texture, depth, viewport[1]})) {
            targetWidth_ = wide;
            targetHeight_ = tall;
        }
    }
    reversedDepth_ = sceneReversedDepth;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, color_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, targetWidth_, targetHeight_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, reversedDepth_ ? GL_DEPTH_COMPONENT32F : GL_DEPTH_COMPONENT24,
                          targetWidth_, targetHeight_);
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
    if (expanded_) {
        // Bound travel to one pixel at the proxy depth. Actual surfaces can
        // have different parallax, especially during fast lateral motion.
        const float focalPixels = .5f * height_ * projection[1][1];
        return glm::distance(camera.position(), origin_) * focalPixels <= proxyDistance_ &&
               coversView(projection * camera.view(), worldQuad_, targetWidth_, targetHeight_);
    }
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

bool DistantSceneCache::trackTurn(const Camera& camera, double seconds) {
    const glm::vec2 angles(camera.yawDegrees(), camera.pitchDegrees());
    const double dt = seconds - previousSeconds_;
    const bool continuous = previousSeconds_ >= 0 && dt > 1e-6 && dt < .1;
    glm::vec2 step = continuous ? angles - lastAngles_ : glm::vec2(0);
    step.x = std::remainder(step.x, 360.f);
    angularVelocity_ = continuous ? step / float(dt) : glm::vec2(0);
    const float speed = glm::length(angularVelocity_);
    const bool sustained = glm::dot(step, lastStep_) > 0 && speed >= 2 && speed <= 240;

    // Revert immediately at 6 m/s. Re-arm below 4.5 m/s to avoid switching
    // repeatedly near the threshold. A gap breaks the motion estimate.
    if (continuous) {
        const float travel = glm::distance(camera.position(), previousEye_);
        fastTravel_ = travel / dt >= (fastTravel_ ? 4.5 : 6.);
    } else if (previousSeconds_ >= 0 && (dt != 0 || camera.position() != previousEye_)) {
        fastTravel_ = true;
    }
    if (fastTravel_ && expanded_) valid_ = false;
    previousEye_ = camera.position();
    previousSeconds_ = seconds;
    lastAngles_ = angles;
    lastStep_ = step;
    return sustained && !fastTravel_;
}

Camera DistantSceneCache::predict(const Camera& camera, const glm::mat4& projection,
                                  const glm::mat4& captureProjection) const {
    const auto current = projection * camera.view();
    // Lead only the background rotation by up to 83 ms. Halve the lead
    // until the capture contains the current view, even on a steep pitch.
    for (float lead = 5.f / 60; lead >= .001f; lead *= .5f) {
        const auto guess = lastAngles_ + lead * angularVelocity_;
        auto candidate = camera;
        candidate.setOrientation(guess.x, guess.y);
        if (coversView(current, proxyPlane(candidate, captureProjection, proxyDistance_),
                       targetWidth_, targetHeight_)) return candidate;
    }
    return camera;
}

void DistantSceneCache::update(const Camera& camera, const glm::mat4& projection, int width, int height, double seconds,
                              const std::function<void(const glm::mat4&, const glm::mat4&)>& draw) {
    resize(width, height);
    stats = {}; stats.active = true;
    const bool turning = adaptive_ && predictionAllowed_ && trackTurn(camera, seconds);
    stats.expanded = expanded_;
    if (reuse(camera, projection, seconds)) return;
    origin_ = camera.position(); refreshedAt_ = seconds;
    expanded_ = turning && targetWidth_ > width && targetHeight_ > height;
    stats.expanded = expanded_;
    auto lens = projection;
    auto capture = camera;
    if (expanded_) {
        lens[0][0] *= float(width) / targetWidth_;
        lens[1][1] *= float(height) / targetHeight_;
        capture = predict(camera, projection, lens);
    }
    worldQuad_ = proxyPlane(capture, lens, proxyDistance_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, expanded_ ? targetWidth_ : width, expanded_ ? targetHeight_ : height);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDepthFunc(reversedDepth_ ? GL_GREATER : GL_LESS);
    glClearDepth(reversedDepth_ ? 0 : 1);
    // Opaque and masked texels write alpha one. Leave the live sky visible
    // between them, including along linearly filtered silhouette edges.
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    draw(capture.view(), lens);
    valid_ = true; stats.refreshed = true;
}

void DistantSceneCache::composite(const Camera& camera, const glm::mat4& projection) {
    const auto transform = projection * camera.view() * worldQuad_;
    glUseProgram(program_);
    glUniform2f(uvScale_, expanded_ ? 1.f : float(width_) / targetWidth_,
                           expanded_ ? 1.f : float(height_) / targetHeight_);
    glUniformMatrix4fv(transform_, 1, GL_FALSE, glm::value_ptr(transform));
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, color_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(vao_); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
} // namespace viewer
