#pragma once

#include <glm/glm.hpp>
#include <vector>

namespace viewer {
struct WeatherState;

// One periodic density tile for the sky and the lights, independent of camera
// position and view. R = density, GB = slopes, A = fine structure.
struct CloudField {
    static constexpr int size = 512;
    static constexpr float sunRadius = .012f, moonRadius = .016f; // Angular radii in radians.
    static const std::vector<glm::u8vec4>& tile();

    CloudField(const WeatherState& weather, double seconds);
    glm::vec4 drift;
    glm::vec4 cover; // Density limits, overcast, layer opacity. Same layout as clouds.frag.

    // Average transmission across a disc, including global overcast.
    float transmission(glm::vec3 direction, float radius) const;
};
} // namespace viewer
