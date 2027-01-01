#include "interior_sun_mask.hpp"
#include "house_floorplan.hpp"

#include <algorithm>
#include <limits>

namespace viewer {
namespace {
using Point = glm::dvec2;
struct Edge {
    Point a, b, low, high, normal;
    Edge(Point p, Point q) : a(p), b(q), low(glm::min(p, q)), high(glm::max(p, q)), normal(p.y-q.y, q.x-p.x) {}
};

enum class Coverage { Outside, Inside, Boundary };

Coverage classify(const std::vector<Edge>& edges, Point low, Point high) {
    bool inside = false;
    for (const auto& edge : edges) {
        if (edge.high.y < low.y || edge.low.y > high.y || edge.high.x < low.x) continue;
        if (edge.low.x <= high.x) {
            // The X/Z intervals overlap. The segment intersects this box if
            // its supporting line also separates two opposite corners.
            const auto negative = glm::lessThan(edge.normal, Point(0));
            const auto first = glm::mix(low, high, negative);
            const auto last = glm::mix(high, low, negative);
            if (glm::dot(first - edge.a, edge.normal) <= 0 && glm::dot(last - edge.a, edge.normal) >= 0)
                return Coverage::Boundary;
        }
        // In the absence of a crossing the whole box has the same parity
        // as its lower corner. Include every ring so holes remain outdoors.
        const auto a = edge.a, b = edge.b;
        if ((a.y > low.y) != (b.y > low.y) && low.x < a.x + (b.x-a.x) * (low.y-a.y) / (b.y-a.y))
            inside = !inside;
    }
    return inside ? Coverage::Inside : Coverage::Outside;
}
} // namespace

InteriorSunMask buildInteriorSunMask(const HouseFloorplan& plan) {
    constexpr int side = InteriorSunMask::side;
    InteriorSunMask mask;
    const auto& outline = plan.footprint;
    if (outline.empty()) return mask;
    auto low = outline.front(), high = low;
    for (const auto p : outline) {
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    if (high.x <= low.x || high.y <= low.y) return mask;
    std::vector<Edge> edges;
    const auto append = [&](const std::vector<glm::vec2>& ring) {
        for (std::size_t i = 0; i < ring.size(); ++i)
            edges.emplace_back(ring[i], ring[(i+1) % ring.size()]);
    };
    append(outline);
    for (const auto& court : plan.courtyards) append(court);

    const auto scale = float(side) / (high - low);
    mask.grid = glm::vec4(low, scale);
    mask.texels.resize(side * side);
    // Cover the shader's 1 mm tolerance and float rounding in world space.
    // This also leaves the outermost cells empty for clamped lookups.
    const Point guard = Point(.003) + Point(glm::max(glm::abs(low), glm::abs(high))) *
        (4.0 * std::numeric_limits<float>::epsilon());
    const Point step = 1.0 / Point(scale);
    // Subdivide only near edges. A courtyard can fit entirely inside a
    // tile, so checking just the four corners would be insufficient.
    const auto fill = [&](auto& visit, int x, int z, int size) -> void {
        const auto a = Point(low) + Point(x, z) * step;
        const auto b = Point(low) + Point(x + size, z + size) * step;
        const auto coverage = classify(edges, a - guard, b + guard);
        if (coverage == Coverage::Inside) {
            for (int row = z; row < z + size; ++row)
                std::fill_n(mask.texels.data() + row * side + x, size, 255);
        } else if (coverage == Coverage::Boundary && size > 1) {
            const int half = size / 2;
            visit(visit, x, z, half);
            visit(visit, x + half, z, half);
            visit(visit, x, z + half, half);
            visit(visit, x + half, z + half, half);
        }
    };
    fill(fill, 0, 0, side);
    return mask;
}
} // namespace viewer
