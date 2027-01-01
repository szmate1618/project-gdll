#include "house_navigation_geometry.hpp"
#include "house_polygon.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace viewer {
namespace {
constexpr float clearance = .35f; // Upright body radius plus the walking wall margin.
float pointDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const auto edge = b - a;
    const float squared = glm::dot(edge, edge);
    const auto delta = p - a - edge * (squared > 0 ? glm::clamp(glm::dot(p - a, edge) / squared, 0.f, 1.f) : 0.f);
    return glm::dot(delta, delta);
}
float cross(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }
// Both ends of the route a-b already passed walkable() against this edge.
// For disjoint segments the minimum distance occurs at an endpoint, so only
// the two wall endpoints still need a clearance check against the route.
bool blocksWalk(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d) {
    const auto ab = b - a, cd = d - c;
    const float divisor = cross(ab, cd);
    if (std::abs(divisor) > 1e-8f) {
        const float t = cross(c - a, cd) / divisor, u = cross(c - a, ab) / divisor;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1) return true;
    }
    return pointDistance(c, a, b) < clearance * clearance || pointDistance(d, a, b) < clearance * clearance;
}
template<class Predicate>
bool anyEdge(const std::vector<glm::vec2>& ring, Predicate matches) {
    if (ring.empty()) return false;
    auto a = ring.back();
    for (const auto b : ring) {
        if (matches(a, b)) return true;
        a = b;
    }
    return false;
}
void cornerCandidates(const std::vector<glm::vec2>& polygon, std::vector<glm::vec2>& result) {
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto point = polygon[i];
        const auto a = glm::normalize(polygon[(i + 1) % polygon.size()] - point);
        const auto b = glm::normalize(polygon[(i + polygon.size() - 1) % polygon.size()] - point);
        for (const auto axis : {a + b, a - b}) {
            const float length = glm::length(axis);
            if (length < 1e-5f) continue;
            for (const float sign : {-1.f, 1.f}) result.push_back(point + axis / length * (.55f * sign));
        }
    }
}
}

HouseNavigationObstacle::HouseNavigationObstacle(float floor, const std::vector<glm::vec2>& footprint)
    : floor_(floor), low_(std::numeric_limits<float>::max()), high_(std::numeric_limits<float>::lowest()),
      footprint_(footprint) {
    for (const auto p : footprint_) {
        low_ = glm::min(low_, p);
        high_ = glm::max(high_, p);
    }
    low_ -= clearance;
    high_ += clearance;
}

bool HouseNavigationObstacle::blocks(glm::vec3 from, glm::vec3 to) const {
    if (std::abs(from.y - floor_) > .25f || std::abs(to.y - floor_) > .25f) return false;
    const glm::vec2 a(from.x, from.z), b(to.x, to.z);
    if (glm::any(glm::lessThan(glm::max(a, b), low_)) || glm::any(glm::greaterThan(glm::min(a, b), high_)))
        return false;
    // Unlike a room-local path, neither endpoint has passed walkable().
    return anyEdge(footprint_, [&](auto c, auto d) {
        return blocksWalk(a, b, c, d) || pointDistance(a, c, d) < clearance * clearance ||
               pointDistance(b, c, d) < clearance * clearance;
    }) || house_polygon::contains(footprint_, a);
}

bool HouseNavigationRoom::walkable(glm::vec2 point) const {
    if (space) {
        if (std::none_of(space->regions.begin(),space->regions.end(),[&](const auto& region) { return house_polygon::contains(region,point); })) return false;
        for (const auto& wall:space->walls) if (pointDistance(point,wall.first,wall.second)<clearance*clearance) return false;
    } else if (!house_polygon::contains(polygon, point)) return false;
    const auto nearEdge = [&](const auto& ring) {
        return anyEdge(ring, [&](auto a, auto b) { return pointDistance(point, a, b) < clearance * clearance; });
    };
    if (!space && nearEdge(polygon)) return false;
    for (const auto& ring : blocked) if (house_polygon::contains(ring, point) || nearEdge(ring)) return false;
    if (space) for (const auto& ring:space->blocked) if (house_polygon::contains(ring,point) || nearEdge(ring)) return false;
    return true;
}

namespace {
// Only use for points validated against this exact walking space and its
// local exclusions. The public query still has to check both endpoints.
bool clearBetweenWalkablePoints(const HouseNavigationRoom& room, glm::vec2 from, glm::vec2 to) {
    // Pad the rejection test for rounding near the clearance threshold.
    const glm::vec2 margin(clearance + .01f);
    const auto low = glm::min(from, to) - margin, high = glm::max(from, to) + margin;
    const auto tooClose = [&](glm::vec2 a, glm::vec2 b) {
        if (std::min(a.x, b.x) > high.x || std::max(a.x, b.x) < low.x ||
            std::min(a.y, b.y) > high.y || std::max(a.y, b.y) < low.y) return false;
        return blocksWalk(from, to, a, b);
    };
    if (room.space) {
        for (const auto& wall : room.space->walls)
            if (tooClose(wall.first, wall.second)) return false;
    } else if (anyEdge(room.polygon, tooClose)) return false;
    for (const auto& ring : room.blocked) if (anyEdge(ring, tooClose)) return false;
    if (room.space) for (const auto& ring : room.space->blocked) if (anyEdge(ring, tooClose)) return false;
    return true;
}
} // namespace

bool HouseNavigationRoom::clearSegment(glm::vec2 from, glm::vec2 to) const {
    return walkable(from) && walkable(to) && clearBetweenWalkablePoints(*this, from, to);
}

void prepareHouseNavigationVisibility(const std::shared_ptr<HouseNavigationSpace>& space) {
    HouseNavigationRoom geometry; geometry.space=space;
    std::vector<glm::vec2> candidates;
    for (const auto& region:space->regions) cornerCandidates(region,candidates);
    for (const auto& hole:space->blocked) cornerCandidates(hole,candidates);
    for (const auto& wall:space->walls) for (const bool reverse:{false,true}) {
        const auto point=reverse ? wall.second : wall.first,other=reverse ? wall.first : wall.second;
        const auto axis=glm::normalize(other-point);const glm::vec2 normal(-axis.y,axis.x);
        bool end=true;
        for (const auto& neighbor:space->walls) for (const bool flipped:{false,true}) {
            const auto a=flipped ? neighbor.second : neighbor.first,b=flipped ? neighbor.first : neighbor.second;
            if (glm::distance(a,point)>.005f || glm::distance(b,point)<.0001f) continue;
            if (glm::dot(glm::normalize(b-point),axis)<.999f) end=false;
        }
        if (!end) continue;
        // Openings can end inside a straight polygon edge. Add clearance
        // candidates around those jambs as well as the original corners.
        for (int x=-1;x<=1;++x) for (int z=-1;z<=1;++z) if (x || z)
            candidates.push_back(point+glm::normalize(axis*float(x)+normal*float(z))*.55f);
    }
    std::sort(candidates.begin(),candidates.end(),[](auto a,auto b) { return a.x<b.x || (a.x==b.x && a.y<b.y); });
    candidates.erase(std::unique(candidates.begin(),candidates.end(),[](auto a,auto b) { return glm::distance(a,b)<.005f; }),candidates.end());
    for (const auto p:candidates) {
        // A construction cut deep inside an open floor contributes no routing
        // corner. Retain only candidates near real walls or blocked openings.
        const auto near = [&](auto a, auto b) { return pointDistance(p, a, b) < .6f * .6f; };
        const bool nearBoundary = std::any_of(space->walls.begin(), space->walls.end(),
                [&](const auto& wall) { return near(wall.first, wall.second); }) ||
            std::any_of(space->blocked.begin(), space->blocked.end(),
                [&](const auto& hole) { return anyEdge(hole, near); });
        if (nearBoundary && geometry.walkable(p)) space->waypoints.push_back(p);
    }
    space->links.resize(space->waypoints.size());
    for (std::size_t i=0;i<space->waypoints.size();++i) for (std::size_t j=i+1;j<space->waypoints.size();++j)
        if (clearBetweenWalkablePoints(geometry, space->waypoints[i], space->waypoints[j])) {
            const float length=glm::distance(space->waypoints[i],space->waypoints[j]);
            space->links[i].push_back({j,length}); space->links[j].push_back({i,length});
        }
}
std::optional<glm::vec3> HouseNavigationRoom::center(const std::vector<glm::vec2>& anchors, const CollisionWorld& world) const {
    glm::vec2 ideal(0), low(std::numeric_limits<float>::max()), high(-low);
    for (const auto p : polygon) { ideal += p / float(polygon.size()); low = glm::min(low, p); high = glm::max(high, p); }
    const auto supported = [&](glm::vec2 p) -> std::optional<glm::vec3> {
        const auto ground = world.staticGroundAt(p.x, p.y, floor - .05f, floor + .05f);
        if (ground && ground->normal.y > .99f) return glm::vec3(p.x, ground->height + .004f, p.y);
        return std::nullopt;
    };
    bool ownClearance = false;
    const auto inRoom = [&](glm::vec2 p) -> std::optional<glm::vec3> {
        // walkable() accepts the entire connected space across open seams.
        if ((space && !house_polygon::contains(polygon, p)) || !walkable(p)) return std::nullopt;
        ownClearance = true;
        return supported(p);
    };
    // The ideal point always won the stable sort at distance zero.
    if (auto center = inRoom(ideal)) return center;

    std::vector<glm::vec2> candidates(anchors);
    for (int x = 1; x < 17; ++x) for (int z = 1; z < 17; ++z)
        candidates.push_back(glm::mix(low, high, glm::vec2(x / 17.f, z / 17.f)));
    cornerCandidates(polygon, candidates);
    for (const auto& ring : blocked) cornerCandidates(ring, candidates);
    if (space) for (const auto& ring:space->blocked) cornerCandidates(ring,candidates);
    std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b) {
        return glm::dot(a - ideal, a - ideal) < glm::dot(b - ideal, b - ideal);
    });
    for (const auto p : candidates) if (auto center = inRoom(p)) return center;
    // A shallow construction fringe need not have its own body-sized center:
    // it is part of the adjoining open room. Use a supported representative
    // in that same walking space. Never conceal a missing floor where the
    // original region does have room for an upright body.
    if (space && !ownClearance) {
        candidates=space->waypoints;
        for (const auto& region:space->regions) {
            glm::vec2 center(0);for (const auto p:region) center+=p/float(region.size());
            candidates.push_back(center);
        }
        for (float radius:{.4f,.55f,.8f,1.2f}) for (int x=-1;x<=1;++x) for (int z=-1;z<=1;++z)
            if (x || z) candidates.push_back(ideal+glm::vec2(x,z)*radius);
        std::stable_sort(candidates.begin(),candidates.end(),[&](auto a,auto b) { return glm::dot(a-ideal,a-ideal)<glm::dot(b-ideal,b-ideal); });
        for (const auto p : candidates) if (walkable(p)) {
            if (auto center = supported(p)) return center;
        }
    }
    return std::nullopt;
}
std::vector<glm::vec3> HouseNavigationRoom::path(glm::vec2 from, glm::vec2 to) const {
    const auto world = [&](glm::vec2 p) { return glm::vec3(p.x, floor + .004f, p.y); };
    if (!walkable(from) || !walkable(to)) return {};
    if (clearBetweenWalkablePoints(*this, from, to)) return {world(from), world(to)};
    std::vector<glm::vec2> points{from, to};
    // Shared waypoints already passed walkable() before linking. Extra
    // room-local exclusions force fresh points and fresh validation.
    const bool shared = space && blocked.empty();
    if (shared) {
        points.insert(points.end(), space->waypoints.begin(), space->waypoints.end());
    } else {
        std::vector<glm::vec2> corners;
        if (space) for (const auto& region : space->regions) cornerCandidates(region, corners);
        else cornerCandidates(polygon, corners);
        for (const auto& ring : blocked) cornerCandidates(ring, corners);
        if (space) for (const auto& ring : space->blocked) cornerCandidates(ring, corners);
        for (const auto p : corners) if (walkable(p)) points.push_back(p);
    }
    const auto none = points.size();
    std::vector<float> distance(points.size(), std::numeric_limits<float>::infinity());
    std::vector<std::size_t> previous(points.size(), none);
    using Entry = std::pair<float, std::size_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> pending;
    distance[0] = 0; pending.emplace(0, 0);
    while (!pending.empty()) {
        const auto [cost, node] = pending.top(); pending.pop();
        if (cost != distance[node]) continue;
        if (node == 1) break;
        const auto visit = [&](std::size_t next, float length, bool knownClear) {
            const float candidate = cost + length;
            // All remaining legs have nonnegative length. Only check clearance
            // when this leg can improve both the waypoint and the final route.
            if (candidate >= distance[next] || candidate >= distance[1]) return;
            if (!knownClear && !clearBetweenWalkablePoints(*this, points[node], points[next])) return;
            distance[next] = candidate; previous[next] = node; pending.emplace(candidate, next);
        };
        if (shared && node >= 2) {
            for (const auto& link : space->links[node - 2]) visit(link.to + 2, link.length, true);
            visit(1, glm::distance(points[node], to), false);
        } else {
            // The direct leg from the start to the goal already failed above.
            for (std::size_t next = node == 0 ? 2 : 1; next < points.size(); ++next) {
                if (cost >= distance[next]) continue;
                visit(next, glm::distance(points[node], points[next]), false);
            }
        }
    }
    if (!std::isfinite(distance[1])) return {};
    std::vector<glm::vec3> result;
    for (std::size_t node = 1; node != none; node = previous[node]) result.push_back(world(points[node]));
    std::reverse(result.begin(), result.end());
    return result;
}

} // namespace viewer
