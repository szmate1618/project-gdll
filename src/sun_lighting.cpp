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

namespace {
// Farthest point along n in the camera cone capped at the shadow fade radius.
// Reflect the camera ray (u,v,-1) into the quadrant facing n. The best unit
// ray is parallel to n inside the cone, otherwise it lies on one of two edges.
double receiverExtent(glm::dvec3 n, glm::dvec2 limit) {
    const double x = std::abs(n.x), y = std::abs(n.y), forward = -n.z;
    constexpr double radius = SunLighting::shadowDistance;
    if (x <= limit.x * forward && y <= limit.y * forward) return radius * glm::length(n);

    // On each edge maximize (a + b*t) / sqrt(c + t*t), including the corner.
    const auto edge = [](double a, double b, double c, double end) {
        const double t = a > 0 ? std::min(b*c/a, end) : end;
        return (a + b*t) / std::sqrt(c + t*t);
    };
    return radius * std::max({0., edge(forward + x*limit.x, y, 1 + limit.x*limit.x, limit.y),
                                  edge(forward + y*limit.y, x, 1 + limit.y*limit.y, limit.x)});
}
} // namespace

SunReceiverRegion sunReceiverRegion(const SunShadowView& light, int resolution, glm::vec3 eye,
                                    const glm::mat4& view, const glm::mat4& projection) {
    SunReceiverRegion region;
    static constexpr auto count = SunReceiverRegion::edgeCount;
    static const auto normals = [] {
        std::array<glm::dvec2, count> result{};
        for (std::size_t i = 0; i < count; ++i) {
            const double angle = glm::two_pi<double>() * i / count;
            result[i] = {std::cos(angle), std::sin(angle)};
        }
        return result;
    }();
    const glm::dvec2 limit(1./projection[0][0], 1./projection[1][1]);
    const glm::dvec2 center(light.projectionView() * glm::vec4(eye,1));
    const auto lightToCamera = glm::dmat3(view) * glm::transpose(glm::dmat3(light.view));
    std::array<double, count> bounds{};
    for (std::size_t i = 0; i < count; ++i) {
        const auto axis = lightToCamera * glm::dvec3(normals[i], 0);
        // Three texels cover the diagonal PCF taps, rasterization and matrix rounding.
        bounds[i] = glm::dot(center, normals[i]) +
                    light.projection[0][0] * receiverExtent(axis, limit) + 6./resolution;
    }
    // Intersect consecutive supporting lines. Unlike a polygon joining sampled
    // camera rays, this encloses the curved boundary between the samples.
    for (std::size_t i = 0; i < count; ++i) {
        const auto j = (i+1) % count;
        const auto lines = glm::transpose(glm::dmat2(normals[i], normals[j]));
        region.footprint[i] = glm::inverse(lines) * glm::dvec2(bounds[i], bounds[j]);
    }

    glm::mat4 crop(1);
    for (int k=0; k<2; ++k) {
        const auto axis = k * (count/4);
        const int lo = std::max(0, int(std::floor(.5*resolution*(1.-bounds[axis+count/2]))));
        const int hi = std::min(resolution, int(std::ceil(.5*resolution*(1.+bounds[axis]))));
        region.scissor[k] = lo;
        region.scissor[k+2] = hi-lo;
        crop[k][k] = float(resolution)/(hi-lo);
        crop[3][k] = float(resolution-hi-lo)/(hi-lo);
    }
    // Preserve the full light-space depth range for off-camera casters.
    region.query = crop * light.projectionView();
    return region;
}

} // namespace viewer
