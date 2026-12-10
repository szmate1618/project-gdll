#include "sun_lighting.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {

SunShadowView sunShadowView(glm::vec3 eye, glm::vec3 sunDirection, int resolution) {
    if (resolution<=0) throw std::invalid_argument("Sun shadow resolution must be positive");
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(eye[axis]) || !std::isfinite(sunDirection[axis]))
            throw std::invalid_argument("Sun shadow view requires finite coordinates");
    const float length = glm::length(sunDirection);
    if (!std::isfinite(length) || length < 0.0001f)
        throw std::invalid_argument("Sun direction must be nonzero");
    const auto sun = sunDirection / length;
    const auto up = std::abs(sun.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const auto rotation = glm::lookAt(glm::vec3(0), -sun, up);
    // Padding protects the fading receiver boundary and PCF footprint.
    constexpr float extent = SunLighting::shadowDistance + 2.0f;
    constexpr float casterReach = 150.0f;
    const float texel = 2.0f * extent / static_cast<float>(resolution);
    auto center = glm::vec3(rotation * glm::vec4(eye, 1));
    center.x = std::round(center.x / texel) * texel;
    center.y = std::round(center.y / texel) * texel;
    center.z += extent + casterReach;
    SunShadowView result;
    result.view = glm::translate(glm::mat4(1), -center) * rotation;
    result.projection = glm::ortho(-extent, extent, -extent, extent,
                                  0.1f, 2.0f * extent + casterReach);
    return result;
}

SunReceiverRegion sunReceiverRegion(const SunShadowView& light, int resolution, glm::vec3 eye,
                                    const glm::mat4& view, const glm::mat4& projection) {
    // Bound the view cone intersected with the receiver sphere along a
    // light-space axis. Each slice fits inside both a box and a cylinder.
    const auto extent = [&](glm::dvec3 axis) {
        const auto n = glm::dmat3(view)*axis;
        constexpr double radius = SunLighting::shadowDistance;
        const double spread = std::abs(n.x)/projection[0][0] + std::abs(n.y)/projection[1][1];
        const double radial = glm::length(glm::dvec2(n));
        double bound = 0;
        constexpr int slices = 32;
        for (int i=0; i<slices; ++i) {
            const double a = radius*i/slices, b = radius*(i+1)/slices;
            const double cylinder = radial*std::sqrt(radius*radius-a*a);
            bound = std::max(bound, std::max(-n.z*a,-n.z*b) + std::min(spread*b,cylinder));
        }
        return std::min(radius,bound);
    };
    const auto matrix = light.projectionView();
    const auto center = matrix*glm::vec4(eye,1);
    glm::mat4 crop(1);
    glm::ivec4 rect{};
    for (int k=0; k<2; ++k) {
        const glm::dvec3 axis = glm::transpose(glm::mat3(light.view))[k];
        const double scale = light.projection[k][k];
        // Round outward and leave room for filtered PCF taps and raster error.
        const int lo = std::max(0,int(std::floor(.5*resolution*(1.+center[k]-extent(-axis)*scale)))-3);
        const int hi = std::min(resolution,int(std::ceil(.5*resolution*(1.+center[k]+extent(axis)*scale)))+3);
        rect[k] = lo;
        rect[k+2] = hi-lo;
        crop[k][k] = float(resolution)/(hi-lo);
        crop[3][k] = float(resolution-hi-lo)/(hi-lo);
    }
    // Preserve the full light-space depth range for off-camera casters.
    return {crop*matrix,rect};
}

} // namespace viewer
