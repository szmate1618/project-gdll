#pragma once

#include "day_night_clock.hpp"
#include "atmosphere.hpp"
#include "night_lighting.hpp"
#include "sun_lighting.hpp"
#include <cstdint>

namespace viewer {

struct LightningStrike {
    std::uint32_t seed = 0;
    float brightness = 0.f;

    // Both strokes share a plane one to six seconds of sound travel away.
    float distanceMeters() const { return 343.f * (1.f + 5.f * float(seed >> 16) / 65535.f); }
};

// Linear RGB colors in the runtime frame (X east, Y up, Z south).
struct DayNightLighting {
    SunLighting sun;
    glm::vec3 fogColor{Atmosphere{}.color};
    glm::vec3 unlitColor{1.0f};
    float nightBlend = 0.0f;
    LightningStrike lightning;
    unsigned moonPhase = 0; // DayNightCycle phase, full for fixed night scenes.
    // Included in the ambient totals. Only this part of night lighting is
    // blocked by crowns, leaving dark adaptation and the base night intact.
    struct {
        glm::vec3 sky{0}, ground{0}, foliage{0};
    } moonlight;

    // Keep beams visible in shade. Three stops less exposure in full daylight
    // leaves room for sunlight on the same surface.
    float beamExposure() const { return glm::mix(.125f, 1.f, nightBlend); }

    // Keep the blue-hour palette until the moon takes over, then let
    // the night lighting and the current weather set the air colour.
    float clearSkyWeight(float overcast, float mist) const {
        return glm::smoothstep(-.105f, -.05f, sun.direction.y) * (1.f - glm::max(overcast, mist));
    }

    // Apply after the weather has attenuated the sun, once per outdoor frame.
    void gradeSunlight();
};

// Stylized east-to-west sun path: sunrise at 06:00, sunset at 18:00.
// Direct light fades out between 12 and 4 degrees above the horizon, bounding
// the visible long-shadow problem without expanding the local shadow volume.
DayNightLighting dayNightLighting(double hour, const SunLighting& day = {},
                                 const NightLighting& night = {}, const Atmosphere& atmosphere = {});

// Only called for rain. Modulates the current frame's ambient and fog colors
// without changing direct illumination, shadow selection or the flashlight.
void applyRainLightning(DayNightLighting& lighting, double animationSeconds);

// Approximate day/night modulation for renderers that already output display
// RGB. Encode the shared linear unlit light once on the CPU, then multiply the
// existing shader color by this tint; white preserves the daylight appearance.
glm::vec3 dayNightDisplayTint(const DayNightLighting& lighting);

} // namespace viewer
