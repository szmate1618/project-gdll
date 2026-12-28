#pragma once

#include "sky_renderer.hpp"
#include <filesystem>
#include <glm/glm.hpp>
#include <string_view>

namespace viewer {

// Shared with the sky gradient. Cloud colour follows the sun even when
// the air over the terrain is already blue.
struct SkyBlend {
    float day, highSun, goldenHour, night, thinAir;

    glm::vec3 color(glm::vec3 blueHour, glm::vec3 daylight, glm::vec3 lowSun) const {
        return glm::mix(glm::mix(blueHour, daylight, day), lowSun, goldenHour);
    }
};

// Draw both cloud layers using the sky pass's VAO and clear-depth test.
class CloudRenderer {
public:
    CloudRenderer(const std::filesystem::path& shaders, std::string_view fogSource);
    ~CloudRenderer();
    CloudRenderer(const CloudRenderer&) = delete;
    CloudRenderer& operator=(const CloudRenderer&) = delete;

    void draw(const glm::mat3& rays, glm::vec3 light, const SkyFog& fog, const SkyBlend& sky,
              const WeatherState& weather, double seconds) const;

private:
    GLuint program_ = 0, texture_ = 0;
    SkyFogUniforms fog_;
    GLint rays_, drift_, light_, shade_, highlight_, cover_;
};

} // namespace viewer
