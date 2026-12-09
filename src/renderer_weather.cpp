#include "renderer.hpp"
#include "rain_renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

Renderer::WetAsphalt::WetAsphalt(const std::filesystem::path& directory) {
    const std::string defines = "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define WET_ASPHALT 1";
    const auto vertex = directory / "basic.vert", fragment = directory / "basic.frag";
    try {
        program = createShaderProgram(vertex, fragment, defines);
        uniforms = BasicShaderUniforms(program);
        daylight = createShaderProgram(vertex, fragment, defines + "\n#define TOWN_DAYLIGHT 1");
        daylightUniforms = BasicShaderUniforms(daylight);
    } catch (...) {
        glDeleteProgram(program);
        glDeleteProgram(daylight);
        throw;
    }
}

Renderer::WetAsphalt::~WetAsphalt() {
    glDeleteProgram(program);
    glDeleteProgram(daylight);
}

void Renderer::selectWetAsphaltShader() {
    if (daylightTown_ && !insideSunShell_) bindBasicProgram(wetAsphalt_->daylight, wetAsphalt_->daylightUniforms);
    else bindBasicProgram(wetAsphalt_->program, wetAsphalt_->uniforms);
}

void Renderer::setRain(bool enabled, bool wetAsphalt, bool splashes) {
    if (!enabled) rain_.reset();
    else if (!rain_ || rain_->splashesEnabled() != splashes) {
        rain_ = std::make_unique<RainRenderer>(shaderDirectory_,
            [this](const VisibilityBounds& area, GLint model, GLint ground) {
                drawRainSurfaces(area, model, ground);
            }, splashes);
    }
    const bool wet = enabled && wetAsphalt && !asphaltSources_.empty();
    if (wet == bool(wetAsphalt_)) return;
    if (wet) wetAsphalt_ = std::make_unique<WetAsphalt>(shaderDirectory_);
    else wetAsphalt_.reset();
    if (distantCache_) distantCache_->invalidate();
}

void Renderer::drawRainSurfaces(const VisibilityBounds& area, GLint modelLocation, GLint groundLocation) {
    // Roofs and splash surfaces share one spatial query, independent of the
    // camera frustum. Their heights accumulate in separate texture channels.
    sceneVisibility_.query(area, shadowScene_);
    glUniform1i(groundLocation, GL_FALSE);
    for (const auto index : shadowScene_) {
        if (fixedExteriorBatchForDraw_[index] == noBuildingBatch) continue;
        const auto& draw = sceneDraws_[index];
        const auto& mesh = model_.meshes[draw.primitive];
        glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(draw.transform));
        glBindVertexArray(mesh.vao);
        glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
    }
    if (groundLocation < 0) return;
    glUniform1i(groundLocation, GL_TRUE);
    for (const auto index : shadowScene_) {
        const auto& draw = sceneDraws_[index];
        if (!draw.terrain && !draw.road) continue;
        const auto& mesh = model_.meshes[draw.primitive];
        glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(draw.transform));
        glBindVertexArray(mesh.vao);
        // Town-sized terrain and road meshes already have a spatial index.
        if (const auto& chunks = staticChunks_[index]) {
            chunks->visibility.query(area, chunks->visible);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, chunks->buffer);
            for (const auto id : chunks->visible) {
                const auto& chunk = chunks->chunks[id];
                glDrawElements(GL_TRIANGLES, chunk.count, GL_UNSIGNED_INT, reinterpret_cast<const void*>(chunk.offset));
            }
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
        } else glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
    }
}

} // namespace viewer
