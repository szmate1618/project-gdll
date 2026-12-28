#include "scene_depth.hpp"
#include "bird_renderer.hpp"
#include "bird_flock.hpp"
#include "dive.hpp"
#include "shader_program.hpp"
#include "visibility.hpp"
#include "player_eyesight.hpp"
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
// Put every vertex beyond the far plane, independent of the animated pose.
glm::mat4 clippedProjection() {
    glm::mat4 matrix(0);
    matrix[3] = {0, 0, 2, 1};
    return matrix;
}

// Element-buffer binding belongs to each VAO and is restored with it.
struct State {
    GLint program = 0, vao = 0, buffer = 0, active = 0, animation = 0, atlas = 0, sampler0 = 0, sampler1 = 0;
    GLint sourceRgb = 0, destinationRgb = 0, sourceAlpha = 0, destinationAlpha = 0;
    GLint equationRgb = 0, equationAlpha = 0;
    GLboolean write = GL_TRUE;
    GLboolean depth = glIsEnabled(GL_DEPTH_TEST), blend = glIsEnabled(GL_BLEND), cull = glIsEnabled(GL_CULL_FACE);
    State() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        glGetIntegerv(GL_BLEND_SRC_RGB, &sourceRgb); glGetIntegerv(GL_BLEND_DST_RGB, &destinationRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &sourceAlpha); glGetIntegerv(GL_BLEND_DST_ALPHA, &destinationAlpha);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &animation);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler0);
        glActiveTexture(GL_TEXTURE1);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &atlas);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler1);
    }
    ~State() {
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_BUFFER, static_cast<GLuint>(animation));
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(atlas));
        glBindSampler(0, static_cast<GLuint>(sampler0)); glBindSampler(1, static_cast<GLuint>(sampler1));
        glActiveTexture(static_cast<GLenum>(active));
        glBindVertexArray(static_cast<GLuint>(vao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(buffer));
        glUseProgram(static_cast<GLuint>(program));
        glDepthMask(write);
        glBlendFuncSeparate(static_cast<GLenum>(sourceRgb), static_cast<GLenum>(destinationRgb),
                            static_cast<GLenum>(sourceAlpha), static_cast<GLenum>(destinationAlpha));
        glBlendEquationSeparate(static_cast<GLenum>(equationRgb), static_cast<GLenum>(equationAlpha));
        if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    }
};
}

BirdRenderer::BirdRenderer(const std::filesystem::path& shaderDirectory, const std::filesystem::path& assetPath) {
    const auto asset = loadBirdAssets(assetPath);
    radius_ = asset.radius; duration_ = asset.duration; frameCount_ = asset.frameCount;
    const State restore;
    try {
        program_ = createShaderProgram(shaderDirectory / "bird.vert", shaderDirectory / "bird.frag");
        projectionViewLocation_ = glGetUniformLocation(program_, "uProjectionView");
        frameLocation_ = glGetUniformLocation(program_, "uFrame");
        frameCountLocation_ = glGetUniformLocation(program_, "uFrameCount");
        vertexCountLocation_ = glGetUniformLocation(program_, "uVertexCount");
        dayNightTintLocation_ = glGetUniformLocation(program_, "uDayNightTint");
        eyesightEnabledLocation_ = glGetUniformLocation(program_, "uEyesightEnabled");
        eyesightLocation_ = glGetUniformLocation(program_, "uEyesight");
        eyeLocation_ = glGetUniformLocation(program_, "uEye");
        hazeColorLocation_ = glGetUniformLocation(program_, "uHazeColor");
        hazeDensityLocation_ = glGetUniformLocation(program_, "uHazeDensity");
        hazeStartLocation_ = glGetUniformLocation(program_, "uHazeStart");
        groundFogLocation_ = glGetUniformLocation(program_, "uGroundFog");
        actorFogScaleLocation_ = glGetUniformLocation(program_, "uActorFogScale");
        glUseProgram(program_);
        glUniform1i(glGetUniformLocation(program_, "uAnimation"), 0);
        glUniform1i(glGetUniformLocation(program_, "uAtlas"), 1);
        glGenTextures(1, &atlas_);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, atlas_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, asset.atlas.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        GLint maximumTexels = 0;
        glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maximumTexels);
        for (std::size_t level = 0; level < 3; ++level) {
            const auto& mesh = asset.meshes[level]; auto& batch = batches_[level];
            if (mesh.samples.size() * 2 > static_cast<std::size_t>(maximumTexels))
                throw std::runtime_error("Pigeon animation exceeds GPU texture-buffer capacity");
            batch.indexCount = static_cast<GLsizei>(mesh.indices.size());
            batch.vertexCount = static_cast<GLint>(mesh.uv.size());
            glGenVertexArrays(1, &batch.vao); glBindVertexArray(batch.vao);
            glGenBuffers(1, &batch.uv); glBindBuffer(GL_ARRAY_BUFFER, batch.uv);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.uv.size() * sizeof(glm::vec2)), mesh.uv.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(glm::vec2), nullptr);
            glGenBuffers(1, &batch.indices); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, batch.indices);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)), mesh.indices.data(), GL_STATIC_DRAW);
            glGenBuffers(1, &batch.instances); glBindBuffer(GL_ARRAY_BUFFER, batch.instances);
            for (GLuint attribute = 3; attribute <= 5; ++attribute) {
                const auto offset = attribute == 3 ? offsetof(FlockBird, position) :
                    attribute == 4 ? offsetof(FlockBird, velocity) : offsetof(FlockBird, phase);
                glEnableVertexAttribArray(attribute);
                glVertexAttribPointer(attribute, attribute == 5 ? 1 : 3, GL_FLOAT, GL_FALSE, sizeof(FlockBird), reinterpret_cast<void*>(offset));
                glVertexAttribDivisor(attribute, 1);
            }
            glGenBuffers(1, &batch.samples); glBindBuffer(GL_ARRAY_BUFFER, batch.samples);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.samples.size() * sizeof(BirdAnimationSample)), mesh.samples.data(), GL_STATIC_DRAW);
            glGenTextures(1, &batch.animation);
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_BUFFER, batch.animation);
            glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, batch.samples);
        }
    } catch (...) { release(); throw; }
}

BirdRenderer::~BirdRenderer() { release(); }
void BirdRenderer::release() noexcept {
    for (auto& batch : batches_) {
        glDeleteBuffers(1, &batch.uv); glDeleteBuffers(1, &batch.indices);
        glDeleteBuffers(1, &batch.instances); glDeleteBuffers(1, &batch.samples);
        glDeleteTextures(1, &batch.animation); glDeleteVertexArrays(1, &batch.vao);
    }
    glDeleteTextures(1, &atlas_);
    if (program_) glDeleteProgram(program_);
}

BirdDrawStats BirdRenderer::draw(const Camera& camera, float aspect, double seconds,
                                 const std::vector<FlockBird>& birds, const glm::vec3& tint,
                                 const Atmosphere* atmosphere) {
    BirdDrawStats stats;
    if (birds.empty()) return stats;
    const auto projection = camera.projection(aspect);
    const auto eyesight = playerAttributes_ ? eyesightRenderSettings(*playerAttributes_, projection[1][1])
                                            : EyesightRenderSettings{};
    const auto projectionView = projection * camera.view();
    const Frustum frustum(projectionView);
    GLint viewport[4]; glGetIntegerv(GL_VIEWPORT, viewport);
    for (auto& list : visible_) list.clear();
    for (const auto& bird : birds) {
        const auto distance = glm::length(bird.position - camera.position());
        if (playerAttributes_ && distance >= eyesight.invisibleDistance) continue;
        const glm::vec3 extent(radius_);
        if (!frustum.intersects(bird.position - extent, bird.position + extent)) continue;
        const auto level = birdDetailLevel(distance, radius_, projection[1][1], viewport[3]);
        visible_[level].push_back(bird);
    }
    const bool empty = visible_[0].empty() && visible_[1].empty() && visible_[2].empty();
    if (empty && !firstDraw_) return stats;
    firstDraw_ = false;
    const State restore;
    auto gpuProjectionView = sceneProjection(camera, aspect) * camera.view();
    if (empty) {
        // Warm the actual scene target and blend state before a turn reveals
        // the first flock. Clip one low-detail bird beyond the far plane.
        visible_.back().push_back(birds.front());
        gpuProjectionView = clippedProjection();
    }
    bindAnimation(gpuProjectionView, seconds);
    glUniform3fv(dayNightTintLocation_, 1, glm::value_ptr(tint));
    glUniform1i(eyesightEnabledLocation_, playerAttributes_.has_value());
    glUniform3f(eyesightLocation_, eyesight.saturation, eyesight.opaqueDistance, eyesight.invisibleDistance);
    glUniform3fv(eyeLocation_, 1, glm::value_ptr(camera.position()));
    glUniform1f(actorFogScaleLocation_, eyesight.fogScale);
    glUniform1f(hazeDensityLocation_, atmosphere ? atmosphere->density : 0.f);
    if (atmosphere) {
        glUniform3fv(hazeColorLocation_, 1, glm::value_ptr(atmosphere->color));
        glUniform1f(hazeStartLocation_, atmosphere->startDistance);
        const auto& fog = atmosphere->groundFog;
        glUniform4f(groundFogLocation_, fog.baseHeight, 1.f / glm::max(fog.height, .001f),
                    fog.density, fog.startDistance);
    } else glUniform4f(groundFogLocation_, 0, 0, 0, 0);
    if (playerAttributes_) {
        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    } else glDisable(GL_BLEND);
    for (std::size_t level = 0; level < 3; ++level) {
        const auto& list = visible_[level];
        if (list.empty()) continue;
        drawBatch(level, list);
        stats.instances[level] = list.size(); stats.triangles += list.size() * static_cast<std::size_t>(batches_[level].indexCount / 3);
    }
    return empty ? BirdDrawStats{} : stats;
}

void BirdRenderer::bindAnimation(const glm::mat4& gpuProjectionView, double seconds) {
    glUseProgram(program_);
    glUniformMatrix4fv(projectionViewLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjectionView));
    // Reduce double time before conversion; all levels share the same cycle.
    const double cycles = seconds / duration_;
    glUniform1f(frameLocation_, static_cast<float>((cycles - std::floor(cycles)) * frameCount_));
    glUniform1i(frameCountLocation_, static_cast<GLint>(frameCount_));
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, atlas_);
    glBindSampler(0, 0); glBindSampler(1, 0);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_CULL_FACE);
}

void BirdRenderer::drawBatch(std::size_t level, const std::vector<FlockBird>& list) {
    const auto& batch = batches_[level];
    glUniform1i(vertexCountLocation_, batch.vertexCount);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_BUFFER, batch.animation);
    glBindVertexArray(batch.vao); glBindBuffer(GL_ARRAY_BUFFER, batch.instances);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(list.size() * sizeof(FlockBird)), list.data(), GL_STREAM_DRAW);
    glDrawElementsInstanced(GL_TRIANGLES, batch.indexCount, GL_UNSIGNED_INT, nullptr, static_cast<GLsizei>(list.size()));
}

void BirdRenderer::drawShadowBatch(const glm::mat4& projectionView, double seconds,
                                   const std::vector<FlockBird>& list) {
    const State restore;
    bindAnimation(projectionView, seconds);
    glUniform1i(eyesightEnabledLocation_, GL_FALSE);
    glUniform1f(hazeDensityLocation_, 0.f);
    glDisable(GL_BLEND);
    drawBatch(1, list);
}

void BirdRenderer::warmDiveShadows() {
    // The driver can specialize the depth-only draw separately from the
    // camera pass. Use the real dive mesh without needing a live flock.
    drawShadowBatch(clippedProjection(), 0., {FlockBird{}});
}

std::size_t BirdRenderer::drawDiveShadows(const glm::mat4& projectionView, double seconds,
                                           const std::vector<FlockBird>& poses, const boid::Checkpoint& state) {
    if (poses.size() != state.birds.size()) return 0;
    auto& list = visible_[1];
    list.clear();
    const Frustum frustum(projectionView);
    const glm::vec3 extent(radius_);
    for (const auto& flock : state.flocks) {
        if (flock.control.mode != boid::Mode::swooping) continue;
        const boid::Divers divers(state.seed, flock);
        for (std::uint32_t lane = 0; lane < divers.count; ++lane) {
            const auto& bird = poses[flock.firstBird + divers.index(lane)];
            if (frustum.intersects(bird.position - extent, bird.position + extent)) list.push_back(bird);
        }
    }
    if (!list.empty()) drawShadowBatch(projectionView, seconds, list);
    return list.size();
}
}
