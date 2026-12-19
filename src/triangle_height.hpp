#pragma once

#include <glm/glm.hpp>
#include <cmath>

namespace viewer {

// Interpolate world Y only inside the triangle's XZ footprint. Double precision
// keeps small faces and shared edges reliable at map-scale coordinates.
inline bool triangleHeightAtXZ(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                               float x, float z, float& y, glm::vec2* barycentric = nullptr) {
    const double ax = a.x, az = a.z;
    const double bx = static_cast<double>(b.x) - ax, bz = static_cast<double>(b.z) - az;
    const double cx = static_cast<double>(c.x) - ax, cz = static_cast<double>(c.z) - az;
    const double px = static_cast<double>(x) - ax, pz = static_cast<double>(z) - az;
    const double determinant = bx * cz - bz * cx;
    if (std::abs(determinant) < 1e-12) return false;
    const double u = (px * cz - pz * cx) / determinant;
    const double v = (bx * pz - bz * px) / determinant;
    if (u < -1e-6 || v < -1e-6 || u + v > 1.000001) return false;
    if (barycentric) *barycentric = glm::vec2(u, v);
    y = static_cast<float>(a.y + u * (b.y - a.y) + v * (c.y - a.y));
    return true;
}

} // namespace viewer
