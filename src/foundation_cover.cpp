#include "foundation_cover.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace viewer {
namespace {
// East, south, height. Keep the actual exported coordinates at cell edges.
glm::dvec3 groundPoint(glm::dvec3 p) { return {p.x, -p.y, p.z}; }

double side(glm::dvec3 a, glm::dvec3 b, glm::dvec3 p) {
    return (b.x-a.x)*(p.y-a.y) - (b.y-a.y)*(p.x-a.x);
}

// Clip the foundation to this terrain triangle, carrying the foundation
// height through each intersection. Corner samples alone can miss a hollow.
bool below(glm::dvec3 a, glm::dvec3 b, glm::dvec3 c, glm::dvec3 p, glm::dvec3 q, glm::dvec3 r) {
    // At most six unique vertices. Allow duplicate intersections at corners.
    std::array<glm::dvec3, 10> polygon{a,b,c}, clipped;
    std::size_t count = 3;
    for (const auto& edge : {std::pair{p,q}, std::pair{q,r}, std::pair{r,p}}) {
        std::size_t size = 0;
        auto prev = polygon[count-1];
        double d = side(edge.first, edge.second, prev);
        for (std::size_t i = 0; i < count; ++i) {
            const auto next = polygon[i];
            const double e = side(edge.first, edge.second, next);
            if ((d < 0) != (e < 0)) clipped[size++] = prev + (next-prev)*(d/(d-e));
            if (e >= 0) clipped[size++] = next;
            prev = next;
            d = e;
        }
        if (!size) return true;
        count = size;
        std::copy_n(clipped.begin(), count, polygon.begin());
    }
    // Both planes are linear. Minimum vertical clearance occurs at a vertex.
    constexpr double clearance = .02; // metres
    const auto normal = glm::cross(q-p, r-p);
    for (std::size_t i = 0; i < count; ++i)
        if (!(glm::dot(normal, polygon[i]-p) <= -clearance*normal.z)) return false;
    return true;
}
} // namespace

FoundationCover::FoundationCover(const Model& model) : grid_(model) {
    if (!grid_.supported()) return;
    const auto& ground = model.draws.front();
    const glm::mat4 enuToWorld({1,0,0,0}, {0,0,-1,0}, {0,1,0,0}, {0,0,0,1});
    if (ground.transform != enuToWorld) return;
    terrain_ = &model.primitives.at(ground.primitive);
    aligned_.resize(model.primitives.size(), true);
    for (const auto& draw : model.draws)
        if (draw.transform != enuToWorld || draw.horizontalMotionRadius) aligned_.at(draw.primitive) = false;
}

bool FoundationCover::buried(std::size_t primitive, glm::dvec3 a, glm::dvec3 b, glm::dvec3 c) const {
    if (!terrain_ || !aligned_.at(primitive)) return false;
    a = groundPoint(a);
    b = groundPoint(b);
    c = groundPoint(c);
    const auto lo = glm::min(a, glm::min(b,c)), hi = glm::max(a, glm::max(b,c));
    const auto center = (lo + hi) * .5;
    const auto radius = float(std::max(hi.x-lo.x, hi.y-lo.y) * .5 + .03);
    glm::ivec2 first, last;
    int stride;
    // patch rejects any grid cell cut by water. It clamps at the edge of
    // the map, so also check the actual outer edges of the returned patch.
    if (!grid_.patch({center.x, 0, center.y}, radius, first, last, stride)) return false;
    const auto point = [&](int x, int y) {
        return groundPoint(terrain_->vertices[y*stride+x].position);
    };
    for (int y = first.y; y <= last.y; ++y)
        if (point(first.x,y).x > lo.x || point(last.x,y).x < hi.x) return false;
    for (int x = first.x; x <= last.x; ++x)
        if (point(x,first.y).y > lo.y || point(x,last.y).y < hi.y) return false;
    for (int y = first.y; y < last.y; ++y) {
        for (int x = first.x; x < last.x; ++x) {
            const auto nw = point(x,y), se = point(x+1,y+1);
            if (!below(a,b,c, nw,point(x+1,y),se) || !below(a,b,c, nw,se,point(x,y+1))) return false;
        }
    }
    return true;
}

} // namespace viewer
