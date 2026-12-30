#pragma once

#include <glm/glm.hpp>
#include <vector>

namespace viewer {

struct DayNightLighting;
struct MuzzleFlashLight;
struct WeatherState;

// Linear RGB lighting for night mode. The flashlight is held near the eyes
// and follows camera aim. Distances are meters; cone angles are degrees from
// its axis. Tree cards receive the beam without using their billboard normals.
struct NightLighting {
    glm::vec3 skyAmbient{0.012f, 0.018f, 0.030f};
    glm::vec3 groundAmbient{0.006f, 0.008f, 0.012f};
    glm::vec3 fogColor{0.004f, 0.007f, 0.015f};
    glm::vec3 flashlightColor{8.0f, 7.6f, 6.8f};
    float flashlightRange = 40.0f;
    static constexpr int flashlightShadowResolution = 1024;
    static constexpr float flashlightShadowNear = 0.05f;
    static constexpr float flashlightShadowDistance = 25.0f;
    static constexpr float flashlightShadowFadeStart = 20.0f;
    float innerAngle = 12.0f;
    float outerAngle = 22.0f;
};

// The disc and the diffuse sky share the clock's eight phases. Apply once
// after the weather, before deriving display tints for the player and scene.
float moonLitFraction(unsigned phase);
void applyMoonlight(DayNightLighting& lighting, const WeatherState& weather, double seconds = 0.);

// One instance per local observer. Advance once per presented scene using
// elapsed seconds, independent of the world clock and accelerated sleep.
// Eye and grenade positions are in world metres. Pass only blast lights.
class DarkAdaptation {
public:
    void apply(DayNightLighting& lighting, float dt, bool heldLight, glm::vec3 eye,
               const std::vector<MuzzleFlashLight>& explosions);
private:
    float adapted_ = 0.f;
};

} // namespace viewer
