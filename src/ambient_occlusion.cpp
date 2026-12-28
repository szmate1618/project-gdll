#include "ambient_occlusion.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float vehicleFade = .65f; // Metres past the body, including ground contact.

void allocate(GLuint texture, GLenum format, GLenum channels, int width, int height, GLint filter) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, channels, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void attachColor(GLuint framebuffer, GLuint texture) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot create ambient occlusion framebuffer");
}
} // namespace

AmbientOcclusion::AmbientOcclusion(const std::filesystem::path& shaders, AmbientOcclusionQuality quality)
    : shaders_(shaders), quality_(quality) {
    loadPrograms(quality == AmbientOcclusionQuality::Balanced);
    glGenVertexArrays(1, &vao_);
    glGenTextures(1, &depth_);
    glGenTextures(1, &foliage_);
    glGenTextures(1, &occlusion_);
    glGenFramebuffers(1, &estimateFramebuffer_);
    glGenFramebuffers(1, &colorFramebuffer_);
}

void AmbientOcclusion::loadPrograms(bool balanced) {
    const auto vertex = shaders_ / "ambient_occlusion.vert";
    const auto defines = balanced ? "#define BALANCED_AO" : "";
    // Keep the active programs usable if loading a new variant fails.
    const auto estimate = createShaderProgram(vertex, shaders_ / "ambient_occlusion.frag", defines);
    GLuint apply = 0, prepare = 0;
    try {
        apply = createShaderProgram(vertex, shaders_ / "ambient_occlusion_apply.frag", defines);
        if (balanced) prepare = createShaderProgram(vertex, shaders_ / "ambient_occlusion_depth.frag");
    } catch (...) {
        glDeleteProgram(apply);
        glDeleteProgram(estimate);
        throw;
    }
    glDeleteProgram(estimate_);
    glDeleteProgram(apply_);
    glDeleteProgram(prepare_);
    estimate_ = estimate;
    apply_ = apply;
    prepare_ = prepare;
    projection_ = glGetUniformLocation(estimate_, "projection");
    vehicleFromView_ = glGetUniformLocation(estimate_, "vehicleFromView");
    vehicleExtents_ = glGetUniformLocation(estimate_, "vehicleExtents");
    depthCoefficients_ = glGetUniformLocation(apply_, "depthCoefficients");
    // Unit 0 retains the original scene depth. Unit 1 carries the result
    // from the previous pass. Unit 2 identifies visible foliage.
    GLint previous;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
    if (prepare_) {
        prepareCoefficients_ = glGetUniformLocation(prepare_, "depthCoefficients");
        glUseProgram(prepare_);
        glUniform1i(glGetUniformLocation(prepare_, "foliageDepth"), 2);
    }
    glUseProgram(estimate_);
    glUniform1i(glGetUniformLocation(estimate_, "sceneDepth"), balanced ? 1 : 0);
    glUniform1i(glGetUniformLocation(estimate_, "foliageDepth"), 2);
    glUseProgram(apply_);
    glUniform1i(glGetUniformLocation(apply_, "foliageDepth"), 2);
    glUniform1i(glGetUniformLocation(apply_, "occlusion"), 1);
    glUseProgram(previous);
}

AmbientOcclusion::~AmbientOcclusion() {
    glDeleteFramebuffers(1, &halfDepthFramebuffer_);
    glDeleteTextures(1, &halfDepth_);
    glDeleteProgram(prepare_);
    glDeleteFramebuffers(1, &colorFramebuffer_);
    glDeleteFramebuffers(1, &estimateFramebuffer_);
    glDeleteTextures(1, &occlusion_);
    glDeleteTextures(1, &depth_);
    glDeleteTextures(1, &foliage_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(apply_);
    glDeleteProgram(estimate_);
}

void AmbientOcclusion::setQuality(AmbientOcclusionQuality quality) {
    const bool balanced = quality == AmbientOcclusionQuality::Balanced;
    if (balanced != bool(prepare_)) loadPrograms(balanced);
    quality_ = quality;
    if (width_ > 0) resizeEstimate();
}

void AmbientOcclusion::resizeEstimate() {
    const int divisor = prepare_ ? 4 : 2;
    const int w = (width_ + divisor - 1) / divisor, h = (height_ + divisor - 1) / divisor;
    GLint texture;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    if (estimateWidth_ != w || estimateHeight_ != h) {
        estimateWidth_ = w;
        estimateHeight_ = h;
        allocate(occlusion_, GL_RG16F, GL_RG, w, h, GL_LINEAR);
    }
    // A one-pixel resize can change the half-size target without changing
    // the quarter-size estimate.
    if (prepare_) {
        if (!halfDepth_) glGenTextures(1, &halfDepth_);
        allocate(halfDepth_, GL_R32F, GL_RED, (width_ + 1) / 2, (height_ + 1) / 2, GL_NEAREST);
        if (!halfDepthFramebuffer_) {
            GLint previous;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous);
            glGenFramebuffers(1, &halfDepthFramebuffer_);
            attachColor(halfDepthFramebuffer_, halfDepth_);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous);
        }
    } else if (halfDepth_) {
        glDeleteFramebuffers(1, &halfDepthFramebuffer_);
        glDeleteTextures(1, &halfDepth_);
        halfDepthFramebuffer_ = halfDepth_ = 0;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
}

void AmbientOcclusion::resize(int width, int height, GLenum depthFormat, GLuint sceneColor) {
    width_ = width;
    height_ = height;
    resizeEstimate();
    GLint texture;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    allocate(depth_, depthFormat, GL_DEPTH_COMPONENT, width, height, GL_NEAREST);
    allocate(foliage_, GL_R32F, GL_RED, width, height, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, texture);
    attachColor(estimateFramebuffer_, occlusion_);
    // Sampling depth while it is attached to the draw target is undefined.
    // Blend directly into the scene via a color-only view of the same texture.
    attachColor(colorFramebuffer_, sceneColor);
}

AmbientOcclusion::FoliagePass::FoliagePass(const AmbientOcclusion* ao) : enabled(ao != nullptr) {
    constexpr GLenum outputs[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    if (enabled) glDrawBuffers(2, outputs);
}

AmbientOcclusion::FoliagePass::~FoliagePass() {
    if (enabled) glDrawBuffer(GL_COLOR_ATTACHMENT0);
}

void AmbientOcclusion::beginFrame(const glm::mat4& view) {
    view_ = view;
    vehicles_.clear();
    FoliagePass cards(this);
    constexpr GLfloat empty[] = {-1.f, 0.f, 0.f, 0.f};
    glClearBufferfv(GL_COLOR, 1, empty);
}

void AmbientOcclusion::addVehicle(const glm::mat4& chassis, glm::vec3 dimensions, float pivotHeight) {
    // Prototype chassis matrices carry scale. The fitted dimensions already
    // include it, so keep only the orientation when locating the box.
    auto box = chassis;
    for (int i = 0; i < 3; ++i) box[i] = glm::normalize(box[i]);
    box[3] += box[1] * (dimensions.y*.5f - pivotHeight);
    box = view_ * box;
    const auto halfSize = dimensions * .5f;
    // Match the shader's depth cutoff. Skip both passes for distant traffic.
    if (-box[3].z - glm::length(halfSize + vehicleFade) < 35.f)
        vehicles_.push_back({box, halfSize});
}

void AmbientOcclusion::estimateVehicles(const glm::mat4& projection) const {
    // Outside the projected regions no estimate is written this frame.
    constexpr GLfloat clear[] = {0, 0, 0, 0};
    glClearBufferfv(GL_COLOR, 0, clear);
    glEnable(GL_SCISSOR_TEST);
    // Every overlapping estimate has the same depth and sample pattern.
    // Keep the strongest falloff and darken the destination only once.
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    const glm::vec2 size(estimateWidth_, estimateHeight_);
    glm::ivec2 minimum(size), maximum(0);
    for (const auto& vehicle : vehicles_) {
        const auto extent = vehicle.halfSize + vehicleFade;
        const auto clip = projection * vehicle.toView;
        glm::vec2 start(1), end(-1);
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 sign(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
            const auto corner = clip * glm::vec4(sign * extent, 1);
            // From the driver's seat the box can cross the eye plane.
            if (corner.w <= 0.f) { start = glm::vec2(-1); end = glm::vec2(1); break; }
            const auto ndc = glm::vec2(corner) / corner.w;
            start = glm::min(start, ndc);
            end = glm::max(end, ndc);
        }
        const glm::ivec2 a(glm::clamp(glm::floor((start*.5f+.5f)*size)-1.f, glm::vec2(0), size));
        const glm::ivec2 b(glm::clamp(glm::ceil((end*.5f+.5f)*size)+1.f, glm::vec2(0), size));
        if (a.x >= b.x || a.y >= b.y) continue;
        glScissor(a.x, a.y, b.x-a.x, b.y-a.y);
        glUniformMatrix4fv(vehicleFromView_, 1, GL_FALSE, glm::value_ptr(glm::inverse(vehicle.toView)));
        glUniform4f(vehicleExtents_, vehicle.halfSize.x, vehicle.halfSize.y, vehicle.halfSize.z, vehicleFade);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        minimum = glm::min(minimum, a);
        maximum = glm::max(maximum, b);
    }
    // Include the upsample filter's footprint, even for odd render sizes.
    const glm::ivec2 a = glm::max(glm::ivec2(0), minimum*2-5);
    const glm::ivec2 b = glm::min(glm::ivec2(width_, height_), maximum*2+5);
    glScissor(a.x, a.y, std::max(0, b.x-a.x), std::max(0, b.y-a.y));
}

void AmbientOcclusion::draw(const glm::mat4& projection, bool reversed, GLuint sceneFramebuffer) const {
    const bool cars = quality_ == AmbientOcclusionQuality::BakedCars;
    if (cars && vehicles_.empty()) return;
    ParticleDrawState state;
    GLint sampler0, sampler1, texture1, sampler2, texture2, scissor[4];
    const bool clipped = cars && glIsEnabled(GL_SCISSOR_TEST);
    if (cars) {
        glGetIntegerv(GL_SCISSOR_BOX, scissor);
        glDisable(GL_SCISSOR_TEST);
    }
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glActiveTexture(GL_TEXTURE2);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler2);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture2);
    glBindSampler(2, 0);
    glBindTexture(GL_TEXTURE_2D, foliage_);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture1);
    glBindSampler(1, 0);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(vao_);

    // View distance = scale / (window depth + offset). Reversed depth uses
    // zero-to-one clip coordinates, conventional depth uses minus-one-to-one.
    const float offset = reversed ? projection[2][2] : (projection[2][2] - 1.f) * .5f;
    const float scale = reversed ? projection[3][2] : projection[3][2] * .5f;
    if (prepare_) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, halfDepthFramebuffer_);
        glViewport(0, 0, (width_ + 1) / 2, (height_ + 1) / 2);
        glUseProgram(prepare_);
        glUniform2f(prepareCoefficients_, offset, scale);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindTexture(GL_TEXTURE_2D, halfDepth_);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, estimateFramebuffer_);
    glViewport(0, 0, estimateWidth_, estimateHeight_);
    glUseProgram(estimate_);
    glUniform4f(projection_, 1.f / projection[0][0], 1.f / projection[1][1], offset, scale);
    if (cars) estimateVehicles(projection);
    else {
        glUniform4f(vehicleExtents_, 0, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, colorFramebuffer_);
    glViewport(0, 0, width_, height_);
    glBindTexture(GL_TEXTURE_2D, occlusion_);
    glUseProgram(apply_);
    glUniform2f(depthCoefficients_, offset, scale);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFramebuffer);
    if (cars) {
        glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        if (!clipped) glDisable(GL_SCISSOR_TEST);
    }
    glBindTexture(GL_TEXTURE_2D, texture1);
    glBindSampler(1, sampler1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, texture2);
    glBindSampler(2, sampler2);
    glBindSampler(0, sampler0);
}
} // namespace viewer
