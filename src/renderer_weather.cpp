#include "renderer.hpp"
#include "rain_renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <utility>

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

namespace {
constexpr float rainLightCutoff = 30.f; // Camera distance in meters.

// Keep only the nearest few sources from the existing scene light lists.
// A pair of headlights always enters or leaves the rain pass together.
template<class T, int Limit>
struct NearbyLights {
    struct Entry {
        float distance = rainLightCutoff;
        T light{};
    };
    std::array<Entry, Limit> entries;

    void offer(float distance, T light) {
        Entry candidate{distance, light};
        for (auto& entry : entries)
            if (candidate.distance < entry.distance) std::swap(candidate, entry);
    }
};
} // namespace

void Renderer::drawRain(const Camera& camera, double seconds, float nightBlend, const FlashlightView& flashlight) {
    RainBeams beams;
    if (nightBlend > 0.f) {
        const auto add = [&](glm::vec3 position, glm::vec3 direction, float distance, bool headlight) {
            const float fade = 1.f - glm::smoothstep(.8f * rainLightCutoff, rainLightCutoff, distance);
            beams.positions[beams.count] = glm::vec4(position, fade);
            beams.directions[beams.count] = glm::vec4(direction, headlight ? 1.f : 0.f);
            ++beams.count;
        };
        if (flashlightEnabled_ && !vehicleDriver_) add(flashlight.position, flashlight.direction, 0.f, false);

        NearbyLights<const FlashlightView*, RainBeams::nearbyFlashlights> handhelds;
        for (std::size_t i = 0; i < remoteFlashlightCount_; ++i) {
            const auto& light = remoteFlashlights_[i];
            handhelds.offer(glm::distance(camera.position(), light.position), &light);
        }
        for (const auto& entry : handhelds.entries)
            if (entry.light) add(entry.light->position, entry.light->direction, entry.distance, false);

        NearbyLights<Headlights, RainBeams::nearbyCars> cars;
        for (const auto car : headlightVehicles_) {
            const auto lights = vehicleHeadlights(car);
            const auto center = .5f * (lights.positions[0] + lights.positions[1]);
            cars.offer(car == vehicleDriver_ ? 0.f : glm::distance(camera.position(), center), lights);
        }
        for (const auto& entry : cars.entries) {
            if (entry.distance >= rainLightCutoff) break;
            for (const auto position : entry.light.positions)
                add(position, entry.light.direction, entry.distance, true);
        }
    }
    rain_->draw(camera, float(width_) / float(height_), seconds, nightBlend, nightLighting_, beams);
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
