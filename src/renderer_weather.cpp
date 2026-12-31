#include "renderer.hpp"
#include "rain_renderer.hpp"
#include "shader_program.hpp"
#include "vehicle_layer.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <limits>
#include <utility>

namespace viewer {

Renderer::WetAsphalt::Surface::Surface(const std::filesystem::path& directory, bool daylight, bool puddles, bool plain) {
    std::string defines = "#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0\n#define WET_ASPHALT 1";
    if (daylight) defines += "\n#define TOWN_DAYLIGHT 1";
    if (puddles) defines += "\n#define RAIN_PUDDLES 1";
    if (plain) defines += "\n#define COSMETICS_OFF";
    program = createShaderProgram(directory / "basic.vert", directory / "basic.frag", defines);
    uniforms = BasicShaderUniforms(program);
    shelterMap = glGetUniformLocation(program, "uShelterMap");
    shelter = glGetUniformLocation(program, "uShelter");
    time = glGetUniformLocation(program, "uRainTime");
    wetness = glGetUniformLocation(program, "uWetness");
}

Renderer::WetAsphalt::Surface::~Surface() { glDeleteProgram(program); }

Renderer::WetAsphalt::WetAsphalt(const std::filesystem::path& directory, bool enabled)
    : puddles(enabled), general(directory, false, enabled, false), daylight(directory, true, enabled, false),
      plainGeneral(directory, false, enabled, true), plainDaylight(directory, true, enabled, true) {}

const Renderer::WetAsphalt::Surface& Renderer::selectWetAsphaltShader() {
    const bool daylight = daylightTown_ && !insideSunShell_;
    const auto& road = cosmeticDetail_ == CosmeticDetail::Off
        ? (daylight ? wetAsphalt_->plainDaylight : wetAsphalt_->plainGeneral)
        : (daylight ? wetAsphalt_->daylight : wetAsphalt_->general);
    bindBasicProgram(road.program, road.uniforms);
    return road;
}

void Renderer::configureWeather(const WeatherOptions& options, const CollisionWorld& world, bool sky, RainEffects rain) {
    // Preload the changing forecast's shaders and noise textures so a front
    // never compiles a shader or bakes a new cloud tile mid-frame.
    setSky(sky, options.changing || options.clouds);
    setFogPatches(options.changing || options.fogPatches ? &world : nullptr);
    setWindDebris(options.changing || options.windDebris ? &world : nullptr);
    setRain(options.changing || options.rain, rain);
    setWeather(options.at(0));
}

void Renderer::setWeather(const WeatherState& state, std::optional<double> weatherSeconds) {
    weatherSeconds_ = weatherSeconds;
    const float wetness = glm::max(state.rain, state.roadWetness);
    if (distantCache_ && wetAsphalt_ && (wetness > 0) != (weather_.roadWetness > 0))
        distantCache_->invalidate();
    weather_ = state;
    weather_.roadWetness = wetness;
}

void Renderer::setRain(bool enabled, RainEffects effects) {
    weather_.rain = weather_.roadWetness = weather_.overcast = enabled ? 1.f : 0.f;
    if (!enabled) rain_.reset();
    else if (!rain_ || rain_->splashesEnabled() != effects.splashes || rain_->tireSprayEnabled() != effects.tireSpray ||
             rain_->roofRunoffEnabled() != effects.roofRunoff) {
        rain_ = std::make_unique<RainRenderer>(shaderDirectory_,
            [this](const VisibilityBounds& area, GLint model, GLint ground) {
                return drawRainSurfaces(area, model, ground);
            }, effects);
    }
    const bool wet = enabled && effects.wetAsphalt && !asphaltSources_.empty();
    if (wet == bool(wetAsphalt_) && (!wet || wetAsphalt_->puddles == effects.puddles)) return;
    if (wet) wetAsphalt_ = std::make_unique<WetAsphalt>(shaderDirectory_, effects.puddles);
    else wetAsphalt_.reset();
    if (distantCache_) distantCache_->invalidate();
}

namespace {
constexpr float rainLightCutoff = 30.f; // Camera distance in meters.

// Reuse the visible car and lighting lists, retaining only a bounded set.
template<class T, int Limit>
struct NearbySources {
    struct Entry {
        float distance = std::numeric_limits<float>::infinity();
        T source{};
    };
    std::array<Entry, Limit> entries;

    void offer(float distance, T source) {
        Entry candidate{distance, source};
        for (auto& entry : entries)
            if (candidate.distance < entry.distance) std::swap(candidate, entry);
    }
};
} // namespace

void Renderer::drawRain(const Camera& camera, double seconds, const DayNightLighting& lighting, const SceneBeams& scene) {
    RainBeams beams;
    if (scene.flashlightFar > 0.f || (vehicleLighting_ && !headlightVehicles_.empty())) {
        const auto add = [&](glm::vec3 position, glm::vec3 direction, float distance, float headlightRange,
                             float power = 1.f, glm::vec4 shape = glm::vec4(0)) {
            const float fade = 1.f - glm::smoothstep(.8f * rainLightCutoff, rainLightCutoff, distance);
            beams.positions[beams.count] = glm::vec4(position, fade * lighting.beamExposure() * power);
            beams.directions[beams.count] = glm::vec4(direction, headlightRange);
            beams.shapes[beams.count] = shape;
            ++beams.count;
        };
        if (scene.handheld) add(scene.flashlight.position, scene.flashlight.direction, 0.f, 0.f);

        NearbySources<const FlashlightView*, RainBeams::nearbyFlashlights> handhelds;
        for (std::size_t i = 0; i < remoteFlashlightCount_; ++i) {
            const auto& light = remoteFlashlights_[i];
            const float distance = glm::distance(camera.position(), light.position);
            if (distance < rainLightCutoff) handhelds.offer(distance, &light);
        }
        for (const auto& entry : handhelds.entries)
            if (entry.source) add(entry.source->position, entry.source->direction, entry.distance, 0.f);

        NearbySources<std::size_t, RainBeams::nearbyCars> cars;
        for (std::size_t i = 0; vehicleLighting_ && i < headlightVehicles_.size(); ++i) {
            const auto origin = scene.rainHeadlights[i].origin;
            if (origin.w == 0.f) continue;
            const auto distance = glm::distance(camera.position(), glm::vec3(origin));
            cars.offer(headlightVehicles_[i] == vehicleDriver_ ? 0.f : distance, i);
        }
        for (const auto& entry : cars.entries) {
            if (entry.distance >= rainLightCutoff) break;
            const auto& beam = scene.rainHeadlights[entry.source];
            add(glm::vec3(beam.origin), glm::vec3(beam.direction), entry.distance, beam.origin.w,
                beam.direction.w, beam.shape);
        }
    }
    TireSpray spray;
    if (rain_->tireSprayEnabled() && vehicleSource_) {
        // Leave room inside the cached height map for the axles, even just
        // before recentering. Replicas provide velocity without local physics.
        constexpr float cutoff = 16.f;
        struct MovingCar { std::size_t id; glm::vec3 velocity; };
        NearbySources<MovingCar, TireSpray::maxCars> cars;
        for (auto id : visibleVehicles_) {
            const auto& car = vehicleInstances_[id];
            if (vehicleRangeLimited_ && !car.detail.visible) continue;
            const float distance = glm::distance(car.center, camera.position());
            if (distance >= cutoff) continue;
            const auto velocity = vehicleSource_->velocity(id);
            if (velocity.x * velocity.x + velocity.z * velocity.z > 4.f) cars.offer(distance, {id, velocity});
        }
        for (const auto& entry : cars.entries) {
            if (entry.distance >= cutoff) break;
            const auto id = entry.source.id;
            const auto& wheels = vehicleInstances_[id].wheels;
            const float radius = vehicleSource_->config(id).tireRadius;
            const float fade = 1.f - glm::smoothstep(12.f, cutoff, entry.distance);
            spray.motion[spray.count] = glm::vec4(entry.source.velocity, fade * weather_.rain);
            for (std::size_t i = 0; i < wheels.size(); ++i) {
                const auto bottom = glm::vec3(wheels[i][3]) - glm::vec3(0, radius, 0);
                spray.wheels[4 * spray.count + i] = glm::vec4(bottom, float(id * 4 + i));
            }
            ++spray.count;
        }
    }
    rain_->draw(camera, float(width_) / float(height_), seconds, lighting.nightBlend, nightLighting_, beams, spray, weather_.rain);
}

bool Renderer::drawRainSurfaces(const VisibilityBounds& area, GLint modelLocation, GLint groundLocation) {
    // Roofs and splash surfaces share one spatial query, independent of the
    // camera frustum. Their heights accumulate in separate texture channels.
    sceneVisibility_.query(area, shadowScene_);
    bool hasShelter = false;
    glUniform1i(groundLocation, GL_FALSE);
    for (const auto index : shadowScene_) {
        if (fixedExteriorBatchForDraw_[index] == noBuildingBatch) continue;
        hasShelter = true;
        const auto& draw = sceneDraws_[index];
        const auto& mesh = model_.meshes[draw.primitive];
        glUniformMatrix4fv(modelLocation, 1, GL_FALSE, glm::value_ptr(draw.transform));
        glBindVertexArray(mesh.vao);
        mesh.drawBound();
    }
    if (groundLocation < 0) return hasShelter;
    glUniform1i(groundLocation, GL_TRUE);
    for (const auto index : shadowScene_) {
        const auto& draw = sceneDraws_[index];
        if (!draw.terrain && !draw.road) continue;
        drawSurfaceRegion(index, area, modelLocation);
    }
    return hasShelter;
}

void Renderer::drawSurfaceRegion(std::size_t index, const VisibilityBounds& area, GLint modelLocation) {
    const auto& draw = sceneDraws_[index];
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
    } else mesh.drawBound();
}

} // namespace viewer
