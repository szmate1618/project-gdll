#define GLM_ENABLE_EXPERIMENTAL
#include "character_paint.hpp"
#include "character_canvas.hpp"
#include <glm/gtx/intersect.hpp>
#include <cmath>
#include <limits>

namespace multiplayer {
std::optional<glm::vec3> pickCharacter(const std::vector<CharacterVertex>& model,
                                      glm::vec3 origin, glm::vec3 direction) {
    float nearest = std::numeric_limits<float>::max();
    bool paintable = false;
    for (std::size_t i = 0; i + 2 < model.size(); i += 3) {
        const auto a = model[i].position, b = model[i+1].position, c = model[i+2].position;
        if (glm::dot(glm::cross(b-a, c-a), direction) >= 0) continue; // GL_BACK
        glm::vec2 uv;
        float t;
        if (glm::intersectRayTriangle(origin, direction, a, b, c, uv, t) && t >= 0 && t < nearest) {
            nearest = t;
            paintable = model[i].garment.a == 0;
        }
    }
    if (!paintable) return {};
    return origin + direction * nearest;
}

namespace {
// Project the sphere separately onto each triangle. A stroke can cross
// texture layers and the head and chest have different texel scales.
bool paintTriangle(CharacterCanvas& canvas, glm::vec3 center,
                   const CharacterVertex& a, const CharacterVertex& b, const CharacterVertex& c) {
    const float radius = canvas.radius;
    const auto low = glm::min(a.position, glm::min(b.position, c.position));
    const auto high = glm::max(a.position, glm::max(b.position, c.position));
    const auto delta = glm::clamp(center, low, high) - center;
    if (glm::dot(delta, delta) > radius * radius) return false;

    constexpr float size = CharacterCanvas::resolution;
    const auto p = a.uv * size, q = b.uv * size, r = c.uv * size;
    const glm::mat2 edges(q-p, r-p);
    if (std::abs(glm::determinant(edges)) < 1e-8f) return false;
    const auto inverse = glm::inverse(edges);
    // Include texels touched by an edge so linear filtering doesn't leave a
    // hairline of the old color where two triangles use different layers.
    const auto gradient = [](glm::vec2 d) { return glm::vec3(-d.x-d.y, d.x, d.y); };
    const auto margin = .5f * (glm::abs(gradient(inverse[0])) + glm::abs(gradient(inverse[1])));
    const glm::ivec2 first(glm::floor(glm::min(p, glm::min(q, r))));
    const glm::ivec2 last(glm::floor(glm::max(p, glm::max(q, r))));
    bool changed = false;
    for (int y = first.y; y <= last.y; ++y) for (int x = first.x; x <= last.x; ++x) {
        const auto uv = inverse * (glm::vec2(x + .5f, y + .5f) - p);
        const glm::vec3 weights(1 - uv.x - uv.y, uv.x, uv.y);
        if (glm::any(glm::lessThan(weights, -margin))) continue;
        const auto point = a.position * weights.x + b.position * weights.y + c.position * weights.z;
        const auto offset = point - center;
        if (glm::dot(offset, offset) <= radius * radius && canvas.paintTexel(int(a.face), x, y))
            changed = true;
    }
    return changed;
}
} // namespace

bool paintCharacter(CharacterCanvas& canvas, const std::vector<CharacterVertex>& model, glm::vec3 center) {
    bool changed = false;
    for (std::size_t i = 0; i + 2 < model.size(); i += 3) {
        if (model[i].garment.a != 0) continue;
        if (paintTriangle(canvas, center, model[i], model[i+1], model[i+2])) changed = true;
    }
    return changed;
}
} // namespace multiplayer
