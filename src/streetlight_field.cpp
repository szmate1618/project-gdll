#include "streetlight_field.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }
float cross(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }
float squared(glm::vec2 v) { return glm::dot(v, v); }
} // namespace

bool StreetlightField::update(glm::vec3 eye, const VisibilityIndex& index, const std::vector<Streetlight>& lamps) {
    constexpr float halfWidth = .5f * size / samplesPerMeter;
    // Keep at least 51 m of coverage on every side, beyond the lighting cutoff.
    if (origin_) {
        const auto delta = glm::abs(xz(eye) - (*origin_ + halfWidth));
        if (std::max(delta.x, delta.y) <= halfWidth - 51.f) return false;
    }
    const auto origin = glm::round(xz(eye) / 16.f) * 16.f - halfWidth;
    origin_ = origin;
    const auto end = origin + size / samplesPerMeter;
    index.query(VisibilityBounds{{origin.x, -1e7f, origin.y}, {end.x, 1e7f, end.y}}, candidates_);
    pixels_.clear();
    for (const auto id : candidates_) {
        const auto& lamp = lamps[id];
        for (std::size_t i = 0; i < lamp.pool.size(); i += 3)
            rasterize(lamp, lamp.pool[i], lamp.pool[i+1], lamp.pool[i+2]);
    }
    return true;
}

bool StreetlightField::nearby(glm::vec3 eye, const std::vector<Streetlight>& lamps) const {
    if (pixels_.empty()) return false;
    for (const auto id : candidates_) {
        const auto& lamp = lamps[id];
        const float reach = 50.f + lamp.radius;
        if (!lamp.pool.empty() && squared(xz(eye) - lamp.center) < reach * reach) return true;
    }
    return false;
}

void StreetlightField::rasterize(const Streetlight& lamp, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    // Reuse the clipped pavement triangles, preserving courtyards, holes and slopes.
    const auto ab = xz(b - a), ac = xz(c - a);
    const float area = cross(ab, ac);
    if (std::abs(area) < 1e-8f) return;
    const auto lo = glm::ivec2(glm::floor((glm::min(xz(a), glm::min(xz(b), xz(c))) - *origin_) * samplesPerMeter));
    const auto hi = glm::ivec2(glm::floor((glm::max(xz(a), glm::max(xz(b), xz(c))) - *origin_) * samplesPerMeter));
    const float inverseRadius2 = 1.f / (lamp.radius * lamp.radius);
    for (int z = std::max(0, lo.y); z <= std::min(size-1, hi.y); ++z) {
        for (int x = std::max(0, lo.x); x <= std::min(size-1, hi.x); ++x) {
            const auto p = *origin_ + (glm::vec2(x, z) + .5f) / samplesPerMeter;
            const auto ap = p - xz(a);
            const float u = cross(ap, ac) / area, v = cross(ab, ap) / area;
            if (u < -1e-5f || v < -1e-5f || u + v > 1.00001f) continue;
            const float r2 = squared(p - lamp.center) * inverseRadius2;
            if (r2 >= 1.f) continue;
            if (pixels_.empty()) pixels_.resize(2 * size * size, glm::vec4(0));
            const int texel = z * size + x;
            auto& pool = pixels_[texel];
            // Use one lamp at overlaps, independent of the current flicker value.
            if (pool.w > 0 && squared(p - glm::vec2(pool)) * pool.w <= r2) continue;
            pool = {lamp.center, a.y + u * (b.y - a.y) + v * (c.y - a.y), inverseRadius2};
            pixels_[size * size + texel] = {lamp.bulb, lamp.flicker ? lamp.phase : -1.f};
        }
    }
}

} // namespace viewer
