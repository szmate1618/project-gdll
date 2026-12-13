#include "stair_geometry.hpp"
#include "model.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
constexpr glm::vec3 up{0, 1, 0};
void quad(Primitive& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, float shade) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto normal = glm::normalize(glm::cross(b - a, c - a));
    for (auto p : {a, b, c, d}) mesh.vertices.push_back({p, normal, {}, {shade, shade, shade, 1}});
    for (auto i : {0, 1, 2, 0, 2, 3}) mesh.indices.push_back(first + i);
}
} // namespace

StairFlight::StairFlight(glm::vec3 lower, glm::vec3 upper, float width)
    : bottom(lower), halfWidth(.5f * width) {
    const float height = upper.y - lower.y;
    const glm::vec3 span{upper.x - lower.x, 0, upper.z - lower.z};
    run = glm::length(span);
    if (!(run > 0 && height > 0 && width > 0)) throw std::invalid_argument("Invalid stair flight");
    uphill = span / run;
    right = glm::cross(uphill, up);
    // Keep room for the forefoot even on the steepest generated ramps.
    const float count = std::min(std::round(height / .18f) - 1, std::floor(run / .225f));
    treads = int(std::clamp(count, 1.f, 127.f));
    rise = height / (treads + 1);
    depth = run / treads;
}

float StairFlight::rampHeight(float distance) const {
    return bottom.y + std::clamp(distance / run, 0.f, 1.f) * ((treads + 1) * rise);
}

float StairFlight::treadHeight(float distance) const {
    if (distance < 0) return bottom.y;
    return bottom.y + (distance >= run ? treads + 1 : 1 + std::floor(distance / depth)) * rise;
}

void StairFlight::appendSteps(Primitive& mesh) const {
    const auto edge = halfWidth * right;
    const auto underside = [&](int i) {
        return bottom + i * depth * uphill + (i * rise * (treads - 1) / treads) * up;
    };
    for (int i = 0; i <= treads; ++i) {
        const auto lower = bottom + i * depth * uphill + i * rise * up;
        const auto nose = lower + rise * up;
        quad(mesh, lower - edge, lower + edge, nose + edge, nose - edge, .72f);
        if (i == treads) break;
        const auto back = nose + depth * uphill;
        quad(mesh, nose - edge, nose + edge, back + edge, back - edge, 1.f);
        const auto a = underside(i), b = underside(i + 1);
        quad(mesh, a + edge, b + edge, back + edge, nose + edge, .84f);
        quad(mesh, a - edge, nose - edge, back - edge, b - edge, .84f);
    }
    const auto end = underside(treads);
    quad(mesh, bottom - edge, end - edge, end + edge, bottom + edge, .75f);
    quad(mesh, end + edge, end - edge, end - edge + rise * up, end + edge + rise * up, .75f);
}
} // namespace viewer
