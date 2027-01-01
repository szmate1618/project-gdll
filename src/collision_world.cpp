#include "zombie_update_profile.hpp"
#include "collision_world.hpp"
#include "building_geometry.hpp"
#include "triangle_height.hpp"
#include "shrub_cover.hpp"
#include "crop_cover.hpp"
#include "collision_box.hpp"
#include "door_collision.hpp"
#include "window_layer.hpp"
#include "box_layer.hpp"
#include "vehicle_layer.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace viewer {
namespace {

constexpr float epsilon = 1e-5f;
// Index identity survives moves. Assign a new one when installing trunks
// so cached queries cannot alias a previous index at the same address.
std::atomic<std::uint64_t> nextWorldId{1};

struct Bounds {
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};
    void include(glm::vec3 p) { low = glm::min(low, p); high = glm::max(high, p); }
    void include(const Bounds& other) { include(other.low); include(other.high); }
    bool intersects(const Bounds& other) const {
        return low.x <= other.high.x && high.x >= other.low.x &&
               low.y <= other.high.y && high.y >= other.low.y &&
               low.z <= other.high.z && high.z >= other.low.z;
    }
};

// A capsule or oriented box projects to an interval on each wall normal.
// Half-spaces also resolve deep overlaps, including both sides of a corner.
bool visitMapWalls(const MapLimits& limits, glm::vec3 center, glm::vec2 half, ContactVisitor visitor) {
    const auto p = limits.project(center);
    const auto wall = [&](int axis, float sign, float depth) {
        if (depth <= 0) return true;
        const auto n = limits.basis[axis] * sign;
        const glm::vec3 normal(n.x, 0, n.y);
        return visitor({normal, center + normal * (depth - half[axis]), depth});
    };
    return wall(0, 1, limits.minimum.x - (p.x - half.x)) &&
           wall(0, -1, (p.x + half.x) - limits.maximum.x) &&
           wall(1, 1, limits.minimum.y - (p.y - half.y)) &&
           wall(1, -1, (p.y + half.y) - limits.maximum.y);
}

struct Triangle {
    glm::vec3 a, b, c, normal;
    int group = -1;
    bool terrain : 1;
    bool road : 1;
    bool roof : 1;
    bool foundation : 1;
    bool wall : 1;
    bool hardSurface : 1;
    bool paintable : 1;
    bool building : 1;

    // Exact world-space bounds, needed only for candidates within a leaf.
    Bounds bounds() const {
        return {glm::min(glm::min(a, b), c), glm::max(glm::max(a, b), c)};
    }
};

// Read accepted collision triangles so unused vertices and inactive detail
// meshes cannot expand the playable floor. Keep the yaw of the first tile.
void includeGroundDraw(std::optional<MapLimits>& bounds, const glm::mat4& transform,
                       const std::vector<Triangle>& triangles, std::size_t first) {
    if (first == triangles.size()) return;
    if (!bounds) {
        glm::vec2 x(transform[0].x, transform[0].z);
        x = glm::dot(x, x) > 1e-10f ? glm::normalize(x) : glm::vec2(1, 0);
        if (x.x < 0) x = -x;
        const glm::vec2 empty(std::numeric_limits<float>::max());
        bounds = MapLimits{empty, -empty, glm::mat2(x, glm::vec2(-x.y, x.x))};
    }
    for (auto i = first; i < triangles.size(); ++i) {
        const auto& t = triangles[i];
        for (const auto point : {t.a, t.b, t.c}) {
            const auto p = bounds->project(point);
            bounds->minimum = glm::min(bounds->minimum, p);
            bounds->maximum = glm::max(bounds->maximum, p);
        }
    }
}

Bounds trunkBounds(const TrunkCollider& trunk) {
    return {trunk.base - glm::vec3(trunk.radius, 0, trunk.radius),
            trunk.base + glm::vec3(trunk.radius, trunk.height, trunk.radius)};
}

float squareLength(glm::vec3 p) { return glm::dot(p, p); }

bool finite(glm::vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

bool segmentBounds(glm::vec3 origin, glm::vec3 target, const Bounds& bounds) {
    const auto delta = glm::dvec3(target) - glm::dvec3(origin);
    double low = 0, high = 1;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(delta[axis]) < 1e-12) {
            if (origin[axis] < bounds.low[axis] - epsilon ||
                origin[axis] > bounds.high[axis] + epsilon) return false;
            continue;
        }
        double a = (static_cast<double>(bounds.low[axis]) - epsilon - origin[axis]) / delta[axis];
        double b = (static_cast<double>(bounds.high[axis]) + epsilon - origin[axis]) / delta[axis];
        if (a > b) std::swap(a, b);
        low = std::max(low, a);
        high = std::min(high, b);
        if (low > high) return false;
    }
    return true;
}

bool segmentTriangle(glm::vec3 origin, glm::vec3 target, const Triangle& triangle, double* hit = nullptr) {
    const auto a = glm::dvec3(triangle.a);
    const auto edge1 = glm::dvec3(triangle.b) - a;
    const auto edge2 = glm::dvec3(triangle.c) - a;
    const auto delta = glm::dvec3(target) - glm::dvec3(origin);
    const auto h = glm::cross(delta, edge2);
    const double determinant = glm::dot(edge1, h);
    if (std::abs(determinant) < 1e-12) return false;
    const auto offset = glm::dvec3(origin) - a;
    const double u = glm::dot(offset, h) / determinant;
    const auto q = glm::cross(offset, edge1);
    const double v = glm::dot(delta, q) / determinant;
    const double fraction = glm::dot(edge2, q) / determinant;
    if (hit) *hit = fraction;
    return u >= -1e-8 && v >= -1e-8 && u + v <= 1.00000001 &&
           fraction >= 0 && fraction <= 1;
}

// Upper height bound of the triangle portion inside an X/Z rectangle. Cold
// candidate refresh only. A triangle clipped by four half-planes has <=7 vertices.
float clippedHeight(const Triangle& triangle, glm::vec3 low, glm::vec3 high) {
    std::array<glm::dvec3,12> polygon{}, next{};
    polygon[0]=triangle.a; polygon[1]=triangle.b; polygon[2]=triangle.c;
    std::size_t count=3;
    for (int axis:{0,2}) for (bool lower:{true,false}) {
        if (!count) return std::numeric_limits<float>::lowest();
        const double bound=lower?low[axis]:high[axis];
        const auto inside=[&](glm::dvec3 p) { return lower?p[axis]>=bound:p[axis]<=bound; };
        std::size_t written=0;
        auto previous=polygon[count-1]; bool wasInside=inside(previous);
        for (std::size_t i=0;i<count;++i) {
            const auto current=polygon[i]; const bool isInside=inside(current);
            if (isInside!=wasInside)
                next[written++]=previous+(current-previous)*((bound-previous[axis])/(current[axis]-previous[axis]));
            if (isInside) next[written++]=current;
            previous=current; wasInside=isInside;
        }
        polygon=next; count=written;
    }
    double maximum=std::numeric_limits<float>::lowest();
    for (std::size_t i=0;i<count;++i) maximum=std::max(maximum,polygon[i].y);
    return float(maximum);
}

glm::vec3 closestTrianglePoint(glm::vec3 p, const Triangle& t, bool* interior=nullptr) {
    if (interior) *interior=false;
    const glm::dvec3 a(t.a), b(t.b), c(t.c), point(p);
    const auto ab = b - a, ac = c - a, ap = point - a;
    const double d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return t.a;
    const auto bp = point - b;
    const double d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return t.b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return glm::vec3(a + (d1 / (d1 - d3)) * ab);
    const auto cp = point - c;
    const double d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return t.c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return glm::vec3(a + (d2 / (d2 - d6)) * ac);
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        return glm::vec3(b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b));
    }
    const double inverse = 1.0 / (va + vb + vc);
    const double v=vb*inverse,w=vc*inverse;
    if (interior) {
        // Float contact points at kilometer-scale coordinates can make an edge
        // numerically tie the face minimum. Keep the old comparison near edges.
        const auto bc=ac-ab;
        const double longest=std::max({glm::dot(ab,ab),glm::dot(ac,ac),glm::dot(bc,bc)});
        const double scale=std::max({1.,std::abs(point.x),std::abs(point.y),std::abs(point.z)});
        const double margin=std::max(.025,16*std::numeric_limits<float>::epsilon()*scale);
        const double weight=std::min({v,w,1-v-w});
        *interior=weight>0 && weight*weight*(va+vb+vc)>margin*margin*longest;
    }
    return glm::vec3(a + ab * v + ac * w);
}

// Upright capsules project to circles in X/Z. A separating triangle edge can
// reject a distant miss without constructing closest points in three dimensions.
// Uncertain cases retain the existing float contact arithmetic below.
bool capsuleProjectionMiss(glm::vec3 p, glm::vec3 q, const Triangle& t, float reach) {
    if (!finite(p) || !finite(q) || !std::isfinite(reach) || reach <= 0 ||
        !std::isfinite(reach * reach)) return false;
    const glm::dvec3 a(t.a), b(t.b), c(t.c), point(p), end(q);
    const auto ab = b - a, ac = c - a;
    const double area = ab.x * ac.z - ab.z * ac.x;
    if (area == 0) return false;
    const double winding = area > 0 ? 1. : -1.;
    const double minimumReach = double(reach) + .025;
    const double minimumSquared = minimumReach * minimumReach;
    double sideSquared = 0, edgeSquared = 1;
    const auto separate = [&](glm::dvec3 u, glm::dvec3 v) {
        const double dx = v.x - u.x, dz = v.z - u.z;
        const double side = winding * (dx * (point.z - u.z) - dz * (point.x - u.x));
        const double length2 = dx * dx + dz * dz, distance2 = side * side;
        if (side < 0 && distance2 > minimumSquared * length2 &&
            distance2 * edgeSquared > sideSquared * length2) {
            sideSquared = distance2; edgeSquared = length2;
        }
    };
    separate(a, b); separate(b, c); separate(c, a);
    // Kept faces avoid the more expensive numerical checks. A rejected face
    // still has to pass every guard and the full coordinate-scaled margin.
    if (sideSquared == 0) return false;
    const auto bc = c - b;
    const double longest2 = std::max({glm::dot(ab, ab), glm::dot(ac, ac), glm::dot(bc, bc)});
    // Bound the conditioning of both the projection and the legacy 3D face
    // algebra. Remote endpoints can also amplify its barycentric cancellation.
    if (!(std::abs(area) > .01 * longest2)) return false;
    const auto pa = point - a, qa = end - a;
    if (!(std::max(glm::dot(pa, pa), glm::dot(qa, qa)) <= 16 * longest2)) return false;
    const auto maxAbs = [](glm::dvec3 v) {
        return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
    };
    const double scale = std::max({1., double(reach), maxAbs(point), maxAbs(end),
                                   maxAbs(a), maxAbs(b), maxAbs(c)});
    // Keep float quartic intermediates in the original edge solver in range.
    if (!(scale <= 0x1p26)) return false;
    const double margin = std::max(.025, 16 * std::numeric_limits<float>::epsilon() * scale);
    if (margin > .25 * double(reach)) return false;
    const double padded = double(reach) + margin;
    return sideSquared > padded * padded * edgeSquared;
}

struct ClosestPair { glm::vec3 segment, triangle; };

ClosestPair closestSegments(glm::vec3 p, glm::vec3 q, glm::vec3 a, glm::vec3 b) {
    const auto d1 = q - p, d2 = b - a, r = p - a;
    const float aa = glm::dot(d1, d1), ee = glm::dot(d2, d2);
    const float f = glm::dot(d2, r);
    float s = 0, t = 0;
    if (aa <= 1e-12f && ee <= 1e-12f) return {p, a};
    if (aa <= 1e-12f) t = glm::clamp(f / ee, 0.0f, 1.0f);
    else {
        const float c = glm::dot(d1, r);
        if (ee <= 1e-12f) s = glm::clamp(-c / aa, 0.0f, 1.0f);
        else {
            const float bb = glm::dot(d1, d2), denominator = aa * ee - bb * bb;
            if (denominator > 1e-12f) s = glm::clamp((bb * f - c * ee) / denominator, 0.0f, 1.0f);
            t = (bb * s + f) / ee;
            if (t < 0) { t = 0; s = glm::clamp(-c / aa, 0.0f, 1.0f); }
            else if (t > 1) { t = 1; s = glm::clamp((bb - c) / aa, 0.0f, 1.0f); }
        }
    }
    return {p + d1 * s, a + d2 * t};
}

ClosestPair closestSegmentTriangle(glm::vec3 p, glm::vec3 q, const Triangle& t) {
    const float dp = glm::dot(p - t.a, t.normal);
    const float dq = glm::dot(q - t.a, t.normal);
    if (dp * dq <= 0 && std::abs(dp - dq) > 1e-9f) {
        const auto hit = p + (q - p) * (dp / (dp - dq));
        const auto onTriangle = closestTrianglePoint(hit, t);
        if (squareLength(hit - onTriangle) < 1e-10f) return {hit, hit};
    }
    bool interior=false;
    ClosestPair best{p,closestTrianglePoint(p,t,&interior)};
    // A face-interior projection attains the plane-distance lower bound.
    // If the axis moves away from the plane, no upper endpoint or edge can be
    // closer. Keep the general path near edges, vertices and plane crossings.
    if (interior && ((dp>0 && dq>=dp) || (dp<0 && dq<=dp))) return best;
    float distanceSquared = squareLength(best.segment - best.triangle);
    const auto consider = [&](ClosestPair pair) {
        const float candidate = squareLength(pair.segment - pair.triangle);
        if (candidate < distanceSquared) { best = pair; distanceSquared = candidate; }
    };
    consider({q, closestTrianglePoint(q, t)});
    consider(closestSegments(p, q, t.a, t.b));
    consider(closestSegments(p, q, t.b, t.c));
    consider(closestSegments(p, q, t.c, t.a));
    return best;
}

std::string buildingName(std::string name) {
    if (name.rfind("building_", 0) != 0) return {};
    for (const std::string suffix : {"_walls", "_roof"}) {
        if (name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            name.resize(name.size() - suffix.size());
            break;
        }
    }
    return name;
}

void appendBox(std::vector<glm::vec3>& lines, const Bounds& b) {
    std::array<glm::vec3, 8> corners;
    for (unsigned i = 0; i < 8; ++i) {
        corners[i] = {i & 1 ? b.high.x : b.low.x, i & 2 ? b.high.y : b.low.y,
                      i & 4 ? b.high.z : b.low.z};
    }
    for (unsigned i = 0; i < 8; ++i) for (unsigned bit : {1u, 2u, 4u}) {
        if (!(i & bit)) { lines.push_back(corners[i]); lines.push_back(corners[i | bit]); }
    }
}

void appendTrunk(std::vector<glm::vec3>& lines, const TrunkCollider& trunk) {
    const glm::vec3 lower = trunk.base + glm::vec3(0, trunk.radius, 0);
    const glm::vec3 upper = trunk.base + glm::vec3(0, trunk.height - trunk.radius, 0);
    constexpr int segments = 16;
    constexpr float pi = 3.14159265358979323846f;
    const auto line = [&](glm::vec3 a, glm::vec3 b) { lines.push_back(a); lines.push_back(b); };
    for (int i = 0; i < segments; ++i) {
        const float a = 2 * pi * i / segments, b = 2 * pi * (i + 1) / segments;
        const glm::vec3 radialA(std::cos(a) * trunk.radius, 0, std::sin(a) * trunk.radius);
        const glm::vec3 radialB(std::cos(b) * trunk.radius, 0, std::sin(b) * trunk.radius);
        line(lower + radialA, lower + radialB);
        line(upper + radialA, upper + radialB);
        if (i % 4 == 0) line(lower + radialA, upper + radialA);
        // Two perpendicular meridians describe each hemispherical end cap.
        const float c = pi * i / segments, d = pi * (i + 1) / segments;
        for (int axis = 0; axis < 2; ++axis) {
            const glm::vec3 horizontal = axis == 0 ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
            for (int end : {-1, 1}) {
                const auto center = end < 0 ? lower : upper;
                line(center + trunk.radius * (horizontal * std::cos(c) + glm::vec3(0, end * std::sin(c), 0)),
                     center + trunk.radius * (horizontal * std::cos(d) + glm::vec3(0, end * std::sin(d), 0)));
            }
        }
    }
}

}  // namespace

struct CollisionWorld::Impl {
    explicit Impl(const Model& model) : water(model) {}
    WaterWorld water;
    std::uint64_t worldId = nextWorldId.fetch_add(1, std::memory_order_relaxed);
    struct Node {
        Bounds bounds;
        // Preorder layout: the left child immediately follows its parent.
        // Leaves store a range in the stable index permutation instead.
        std::uint32_t firstOrRight = 0, count = 0;
    };
    struct Group {
        Bounds bounds;
        bool namedBuilding = false;
        std::size_t wall = SIZE_MAX;
        bool fence = false, wire = false;
    };
    std::unique_ptr<WindowLayer> windows;
    std::vector<CrawlOpening> crawlOpenings;
    std::size_t wall(const Triangle& t) const { return t.wall ? groups[t.group].wall : SIZE_MAX; }
    StaticCollisionFace staticFace(const Triangle& t) const {
        const auto draw=wall(t);
        return {faceIds[&t - triangles.data()],{t.a,t.b,t.c},t.hardSurface,t.terrain,
                windows && windows->forDraw(draw) ? draw : SIZE_MAX,t.paintable,t.building};
    }
    template<class Visitor>
    bool visitMasonry(const Triangle& t,const Bounds& region,Visitor visit) const {
        if (t.wall && windows && windows->hasCutouts()) {
            if (const auto* faces=windows->masonry(staticFace(t))) {
                for (const auto& face:*faces) {
                    if (!region.intersects({face.low,face.high})) continue;
                    auto part=t;
                    part.a=face.vertices[0]; part.b=face.vertices[1]; part.c=face.vertices[2];
                    if (!visit(part)) return false;
                }
                return true;
            }
        }
        return visit(t);
    }
    template<class Visitor>
    bool visitSashes(const Bounds& region, Visitor visit, bool swungOnly=false, std::uint32_t omit=UINT32_MAX) const {
        if (windows && windows->hasCutouts()) {
            const auto ids=swungOnly ? windows->nearbySwung(region.low,region.high)
                                     : windows->nearby(region.low,region.high);
            for (auto id:ids) {
                if (id==omit || !windows->active(windows->building(id))) continue;
                for (const auto& box:windows->colliders(id)) {
                    // The grid covers the whole swing. Test each actual rail
                    // before sending it to the convex contact solver.
                    const auto [low,high]=collisionBoxBounds(box,.001f);
                    if (region.intersects({low,high}) && !visit(box)) return false;
                }
            }
        }
        return true;
    }
    std::vector<Triangle> triangles;
    std::vector<std::uint32_t> faceIds; // Leaf slot to original construction index.
    std::vector<Node> nodes;
    std::vector<Group> groups;
    std::vector<TrunkCollider> trunks;
    std::vector<std::uint32_t> trunkOrder;
    std::vector<Node> trunkNodes;
    Bounds bounds;
    std::optional<MapLimits> limits;
    bool enclosed = false;
    CollisionStats stats;
    bool hasTerrain = false;
    const DoorLayer* doors = nullptr;
    BoxLayer* boxes = nullptr;
    BoxLayer* itemBoxes = nullptr;
    std::array<BoxLayer*, 2> boxLayers() const {
        return {boxes, itemBoxes == boxes ? nullptr : itemBoxes};
    }
    VehicleLayer* vehicles = nullptr;
    // The borrowed layers each keep their physics world for their lifetime.
    // Only the world identity is reusable. Bodies can move between any two queries.
    const PhysicsWorld* sharedPropWorld = nullptr;
    void refreshPropWorld() {
        sharedPropWorld = nullptr;
        const PhysicsWorld* world = vehicles ? vehicles->physicsWorld().get() : nullptr;
        int layers = vehicles ? 1 : 0;
        for (const auto* layer : boxLayers()) if (layer) {
            const auto* next = layer->physicsWorld().get();
            if (world && world != next) return;
            world = next;
            ++layers;
        }
        if (layers > 1) sharedPropWorld = world;
    }

    bool mayHitProps(const Bounds& bounds) const {
        if (!sharedPropWorld || !finite(bounds.low) || !finite(bounds.high)) return true;
        // The default filter covers every layer's category mask, including
        // newly added items. Only an empty query can skip the ordered tests.
        const auto& lo = bounds.low;
        const auto& hi = bounds.high;
        bool hit = false;
        b3World_OverlapAABB(sharedPropWorld->id(), {{lo.x,lo.y,lo.z}, {hi.x,hi.y,hi.z}},
                            b3DefaultQueryFilter(), [](b3ShapeId, void* context) {
            *static_cast<bool*>(context) = true;
            return false;
        }, &hit);
        return hit;
    }

    CharacterContactSource characters;
    std::unique_ptr<ShrubCover> shrubs;
    std::unique_ptr<CropCover> crops;
    std::unique_ptr<CollisionWorld> runtime;
    std::uint64_t runtimeRevision = 0;

    void addTriangle(const CollisionFace& face, float winding, int group, bool terrain, bool roof,
                     bool wallBase, bool road, bool hardSurface, bool paintStructure, bool buildingInterior) {
        Triangle triangle{};
        triangle.a = face[0]; triangle.b = face[1]; triangle.c = face[2];
        const auto cross = glm::cross(glm::dvec3(triangle.b) - glm::dvec3(triangle.a),
                                       glm::dvec3(triangle.c) - glm::dvec3(triangle.a));
        const double length = glm::length(cross);
        if (!finite(triangle.a) || !finite(triangle.b) || !finite(triangle.c) || !std::isfinite(length) || length < 1e-10) {
            ++stats.skippedDegenerateTriangles;
            return;
        }
        triangle.normal = glm::vec3(cross / length) * winding;
        const auto extent = triangle.bounds();
        triangle.group = group;
        // The upper face of a bridge is road ground for spawns and streamed
        // vehicle support. Its side walls and underside stay solid obstacles.
        triangle.terrain = terrain || (road && triangle.normal.y > .001f);
        triangle.hardSurface = hardSurface;
        triangle.road = road;
        triangle.roof = roof;
        triangle.foundation = wallBase && triangle.normal.y < 0;
        triangle.wall = wallBase && std::abs(triangle.normal.y) < .70710678f;
        // Streamed interiors also contain invisible stair ramps. Only upright
        // partitions and level slabs can support a visible coat of paint.
        const float slope=std::abs(triangle.normal.y);
        triangle.paintable=(triangle.terrain && slope>.25f) || triangle.wall || triangle.foundation ||
            (paintStructure && (slope<.01f || slope>.999f));
        triangle.building=roof || triangle.wall || triangle.foundation ||
            (buildingInterior && (slope<.01f || slope>.999f));
        bounds.include(extent);
        if (group >= 0) groups[static_cast<std::size_t>(group)].bounds.include(extent);
        triangles.push_back(triangle);
        stats.terrainTriangles += triangle.terrain;
        stats.buildingTriangles += group >= 0 && groups[static_cast<std::size_t>(group)].namedBuilding;
    }

    const Triangle* pelletSurface(WindowView view,glm::vec3 end,double& nearest) const {
        const auto origin=view.eye;
        // Visit the nearer child first and shorten the search at every blocker.
        // Long scoped misses must not enumerate the AABB of a town-wide ray.
        struct Visit { std::uint32_t node; double enter; };
        const auto delta=glm::dvec3(end)-glm::dvec3(origin);
        const auto entry=[&](std::uint32_t id) {
            const auto& bounds=nodes[id].bounds;
            double low=0, high=nearest;
            for (int d=0;d<3;++d) {
                if (std::abs(delta[d])<1e-12) {
                    if (origin[d]<bounds.low[d]-epsilon || origin[d]>bounds.high[d]+epsilon) return 2.;
                    continue;
                }
                const double a=(double(bounds.low[d])-epsilon-origin[d])/delta[d];
                const double b=(double(bounds.high[d])+epsilon-origin[d])/delta[d];
                low=std::max(low,std::min(a,b)); high=std::min(high,std::max(a,b));
                if (low>high) return 2.;
            }
            return low;
        };
        std::array<Visit,64> stack{};
        unsigned count=nodes.empty()?0:1;
        const Triangle* result=nullptr;
        while (count) {
            const auto v=stack[--count];
            if (v.enter>nearest) continue;
            const auto& node=nodes[v.node];
            if (!node.count) {
                const auto left = v.node + 1, right = node.firstOrRight;
                Visit a{left,entry(left)},b{right,entry(right)};
                if (a.enter>b.enter) std::swap(a,b);
                if (b.enter<=nearest) stack[count++]=b;
                if (a.enter<=nearest) stack[count++]=a;
                continue;
            }
            for (auto i=node.firstOrRight;i<node.firstOrRight+node.count;++i) {
                const auto& t=triangles[i];
                double f;
                if (!segmentTriangle(origin,end,t,&f) || f>nearest) continue;
                const auto draw=wall(t);
                if (t.wall && windows && windows->aperture(draw,glm::vec3(glm::dvec3(origin)+delta*f),view)) continue;
                nearest=f; result=&t;
            }
        }
        return result;
    }

    // Traverse only nodes crossed by the segment, stopping on the first
    // blocker. Both static geometry and trunks retain their spatial indexes.
    template <class Blocker>
    bool segmentBlocked(const std::vector<Node>& hierarchy,
                        glm::vec3 origin, glm::vec3 target, Blocker blocks) const {
        if (hierarchy.empty()) return false;
        std::array<std::uint32_t, 64> stack{};
        std::size_t count = 1;
        while (count) {
            const auto index = stack[--count];
            const auto& node = hierarchy[index];
            if (!segmentBounds(origin, target, node.bounds)) continue;
            if (node.count) {
                for (auto i = node.firstOrRight; i < node.firstOrRight + node.count; ++i)
                    if (blocks(i)) return true;
            } else {
                stack[count++] = index + 1;
                stack[count++] = node.firstOrRight;
            }
        }
        return false;
    }

    static std::uint32_t build(std::vector<Node>& hierarchy, std::vector<std::uint32_t>& indices,
                               const std::vector<Bounds>& boxes, std::uint32_t begin, std::uint32_t end) {
        const auto index = static_cast<std::uint32_t>(hierarchy.size());
        hierarchy.emplace_back();
        Bounds region, centers;
        for (auto i = begin; i < end; ++i) {
            const auto& box = boxes[indices[i]];
            region.include(box);
            centers.include((box.low + box.high) * 0.5f);
        }
        hierarchy[index].bounds = region;
        if (end - begin <= 8) {
            hierarchy[index].firstOrRight = begin;
            hierarchy[index].count = end - begin;
            return index;
        }
        const auto extent = centers.high - centers.low;
        int axis = extent.y > extent.x ? 1 : 0;
        if (extent.z > extent[axis]) axis = 2;
        const auto middle = begin + (end - begin) / 2;
        std::nth_element(indices.begin() + begin, indices.begin() + middle, indices.begin() + end,
            [&](std::uint32_t a, std::uint32_t b) {
                return boxes[a].low[axis] + boxes[a].high[axis] < boxes[b].low[axis] + boxes[b].high[axis];
            });
        build(hierarchy, indices, boxes, begin, middle);
        const auto right = build(hierarchy, indices, boxes, middle, end);
        hierarchy[index].firstOrRight = right;
        return index;
    }

    // Only the builder repeatedly visits every box. Release its scratch space
    // before constructing the next index or returning to the frame loop.
    template <class GetBounds>
    static void buildIndex(std::vector<Node>& hierarchy, std::vector<std::uint32_t>& indices,
                           std::size_t size, GetBounds getBounds) {
        if (!size) return;
        std::vector<Bounds> boxes;
        boxes.reserve(size);
        for (std::size_t i = 0; i < size; ++i) boxes.push_back(getBounds(i));
        indices.resize(size);
        std::iota(indices.begin(), indices.end(), 0u);
        hierarchy.reserve(size / 3 + 1);
        build(hierarchy, indices, boxes, 0, static_cast<std::uint32_t>(size));
    }

    template <class Callback> bool visitTriangles(const Bounds& region, Callback callback) const {
        if (nodes.empty()) return true;
        // Median splitting bounds depth to fewer than 32 for uint32 indices.
        std::array<std::uint32_t, 64> stack{};
        std::size_t count = 1;
        while (count) {
            const auto index = stack[--count];
            const auto& node = nodes[index];
            if (!node.bounds.intersects(region)) continue;
            if (node.count) {
                for (auto i = node.firstOrRight; i < node.firstOrRight + node.count; ++i) {
                    const auto& t = triangles[i];
                    if (t.bounds().intersects(region) && !callback(t)) return false;
                }
            } else {
                stack[count++] = index + 1;
                stack[count++] = node.firstOrRight;
            }
        }
        return true;
    }

    template <class Callback> void query(const Bounds& region, Callback callback) const {
        visitTriangles(region, [&](const Triangle& triangle) { callback(triangle); return true; });
    }

    template <class Callback> bool visitTrunksIndexed(const Bounds& region, Callback callback) const {
        if (trunkNodes.empty()) return true;
        std::array<std::uint32_t, 64> stack{};
        std::size_t count = 1;
        while (count) {
            const auto index = stack[--count];
            const auto& node = trunkNodes[index];
            if (!node.bounds.intersects(region)) continue;
            if (node.count) {
                for (auto i = node.firstOrRight; i < node.firstOrRight + node.count; ++i) {
                    const auto& trunk = trunks[trunkOrder[i]];
                    if (trunkBounds(trunk).intersects(region) && !callback(trunkOrder[i], trunk)) return false;
                }
            } else {
                stack[count++] = index + 1;
                stack[count++] = node.firstOrRight;
            }
        }
        return true;
    }

    template <class Callback> void queryTrunks(const Bounds& region, Callback callback) const {
        visitTrunksIndexed(region, [&](std::uint32_t, const TrunkCollider& trunk) {
            callback(trunk); return true;
        });
    }
    template <class Callback> void queryTrunksIndexed(const Bounds& region, Callback callback) const {
        visitTrunksIndexed(region, [&](std::uint32_t id, const TrunkCollider& trunk) {
            callback(id,trunk); return true;
        });
    }

};

CollisionWorld::CollisionWorld(const Model& model, const std::vector<TrunkCollider>& trunks, const DoorLayer* doors,
                               bool collideTerrainOverlays)
    : impl_(std::make_unique<Impl>(model)) {
    auto& data = *impl_;
    data.doors = doors;
    const auto openings = doors ? collisionDoorOpenings(model, *doors) : std::vector<std::vector<DoorOpening>>(model.draws.size());
    std::unordered_map<std::string, int> buildingGroups;
    std::optional<MapLimits> importedGround;
    for (std::size_t drawIndex = 0; drawIndex < model.draws.size(); ++drawIndex) {
        const auto& draw = model.draws[drawIndex];
        if (draw.name.rfind("water_surface_", 0) == 0) continue;
        if (draw.terrainOverlay && !collideTerrainOverlays) continue;
        if (draw.detailDistance > 0.0f && !draw.lowDetail) continue;
        if (draw.primitive >= model.primitives.size()) continue;
        const auto& primitive = model.primitives[draw.primitive];
        // Mirrored nodes reverse the index winding, while the renderer flips
        // its front-face convention. Preserve the same physical surface side.
        const float winding = glm::determinant(glm::mat3(draw.transform)) < 0 ? -1.0f : 1.0f;
        const auto namedBuilding = buildingName(draw.name);
        const bool road = draw.name.rfind("road", 0) == 0;
        const bool bridge = draw.name.rfind("bridge_slab_", 0) == 0;
        const bool terrain = draw.name.rfind("terrain", 0) == 0 || road;
        const bool hardSurface = !terrain && (!namedBuilding.empty() || bridge ||
            draw.name.find("wall") != std::string::npos || draw.name.find("floor") != std::string::npos ||
            draw.name.find("ceiling") != std::string::npos || draw.name.find("roof") != std::string::npos);
        const bool roof = !namedBuilding.empty() && draw.name.find("_roof") != std::string::npos;
        const bool wallBase = !namedBuilding.empty() && draw.name.size() >= 6 &&
                              draw.name.compare(draw.name.size() - 6, 6, "_walls") == 0;
        const bool importedGroundDraw = draw.name == "ground" || draw.name == "Ground" ||
            draw.name.find(" ground") != std::string::npos;
        const bool buildingInterior = draw.name=="house_interior" || draw.name=="building_interior_floor" ||
            draw.name=="wall" || draw.name=="walls";
        const bool paintStructure = importedGroundDraw || buildingInterior || draw.name=="floor";
        int group = -1;
        if (!terrain) {
            if (!namedBuilding.empty()) {
                const auto inserted = buildingGroups.emplace(namedBuilding, static_cast<int>(data.groups.size()));
                group = inserted.first->second;
                if (inserted.second) data.groups.push_back({{}, true});
            } else {
                group = static_cast<int>(data.groups.size());
                data.groups.push_back({{}, false});
                auto& added = data.groups.back();
                added.fence = draw.name.rfind("fences_", 0) == 0 || draw.name.rfind("guardrails_", 0) == 0;
                added.wire = draw.name.rfind("fences_chain_link", 0) == 0;
            }
        }
        if (wallBase && draw.lowDetail) {
            data.groups.at(group).wall=drawIndex;
            // Use the accepted collision cuts, including the node transform.
            // Several masked triangles can describe one under-door opening.
            const auto first = data.crawlOpenings.size();
            for (const auto& cut : openings[drawIndex]) {
                if (!cut.crawl) continue;
                auto center = cut.hinge + cut.right * (.5f * cut.width);
                center.y = .5f * (cut.bottom + cut.top);
                const auto sameGap = [&](const CrawlOpening& gap) {
                    return glm::distance(gap.center,center) < .5f;
                };
                if (std::none_of(data.crawlOpenings.begin()+first, data.crawlOpenings.end(), sameGap))
                    data.crawlOpenings.push_back({drawIndex,center});
            }
        }
        const auto firstTriangle = data.triangles.size();
        const BuildingMeshView mesh(primitive);
        for (std::size_t i = 0; i + 2 < mesh.indexCount(); i += 3) {
            const auto ia = mesh.index(i), ib = mesh.index(i + 1), ic = mesh.index(i + 2);
            if (ia >= mesh.vertexCount() || ib >= mesh.vertexCount() || ic >= mesh.vertexCount()) continue;
            const CollisionFace original{{glm::vec3(draw.transform * glm::vec4(mesh.position(ia), 1)),
                                          glm::vec3(draw.transform * glm::vec4(mesh.position(ib), 1)),
                                          glm::vec3(draw.transform * glm::vec4(mesh.position(ic), 1))}};
            if (openings[drawIndex].empty()) data.addTriangle(original, winding, group, terrain, roof, wallBase, road || bridge, hardSurface, paintStructure, buildingInterior);
            else for (const auto& face : cutCollisionDoorways(original, openings[drawIndex]))
                data.addTriangle(face, winding, group, terrain, roof, wallBase, road, hardSurface, paintStructure, buildingInterior);
        }
        // Roads and scenery may overhang the terrain. Imported scenes can
        // instead have a named floor, such as the checker ground.
        if (road || draw.terrainOverlay) continue;
        if (terrain)
            includeGroundDraw(data.limits, draw.transform, data.triangles, firstTriangle);
        else if (importedGroundDraw)
            includeGroundDraw(importedGround, draw.transform, data.triangles, firstTriangle);
    }
    if (!data.limits) data.limits = importedGround;
    data.stats.triangles = data.triangles.size();
    data.stats.buildings = buildingGroups.size();
    data.hasTerrain = data.stats.terrainTriangles > 0;
    Impl::buildIndex(data.nodes, data.faceIds, data.triangles.size(),
                     [&](std::size_t i) { return data.triangles[i].bounds(); });
    // Read each leaf sequentially. Walking caches keep physical slots,
    // while masonry and physics still see the original construction IDs.
    if (data.nodes.size() > 1) {
        std::vector<Triangle> sorted;
        sorted.reserve(data.triangles.size());
        for (auto id : data.faceIds) sorted.push_back(data.triangles[id]);
        data.triangles.swap(sorted);
    }
    data.stats.bvhNodes = data.nodes.size();
    data.stats.allocatedBytes = data.triangles.capacity()*sizeof(Triangle) +
        data.faceIds.capacity()*sizeof(std::uint32_t) + data.nodes.capacity()*sizeof(Impl::Node) +
        data.groups.capacity()*sizeof(Impl::Group) + data.crawlOpenings.capacity()*sizeof(CrawlOpening);
    if (!trunks.empty()) installTrunks(trunks);
}

void CollisionWorld::encloseMap() {
    if (impl_->enclosed) return;
    if (!impl_->limits) {
        const auto& b = impl_->bounds;
        impl_->limits = MapLimits{{b.low.x,b.low.z}, {b.high.x,b.high.z}};
    }
    auto& limits = *impl_->limits;
    if (glm::any(glm::greaterThanEqual(limits.minimum, limits.maximum))) return;
    // Leave solid ground under small objects through solver penetration/slop.
    const auto inset = glm::min(glm::vec2(.05f), (limits.maximum - limits.minimum) * .01f);
    limits.minimum += inset;
    limits.maximum -= inset;
    impl_->enclosed = true;
}

const MapLimits* CollisionWorld::mapLimits() const {
    return impl_->enclosed ? &*impl_->limits : nullptr;
}

void CollisionWorld::installTrunks(std::vector<TrunkCollider> trunks) {
    auto& data = *impl_;
    if (!data.trunks.empty()) throw std::logic_error("Trunks already installed");
    if (trunks.empty()) return;
    for (const auto& trunk : trunks) {
        if (!finite(trunk.base) || !std::isfinite(trunk.radius) || !std::isfinite(trunk.height) ||
            trunk.radius <= 0 || trunk.height < 2 * trunk.radius) {
            throw std::invalid_argument("Trunk collision capsule requires finite coordinates, positive radius, and height >= twice radius");
        }
        const auto bounds = trunkBounds(trunk);
        if (!finite(bounds.low) || !finite(bounds.high)) {
            throw std::invalid_argument("Trunk collision capsule bounds exceed floating-point range");
        }
    }
    std::vector<Impl::Node> nodes;
    std::vector<std::uint32_t> order;
    Impl::buildIndex(nodes, order, trunks.size(), [&](std::size_t i) { return trunkBounds(trunks[i]); });
    data.trunks = std::move(trunks);
    data.trunkNodes = std::move(nodes);
    data.trunkOrder = std::move(order);
    // Invalidate any candidates collected before the trunk index existed.
    data.worldId = nextWorldId.fetch_add(1, std::memory_order_relaxed);
    data.stats.trunks = data.trunks.size();
    data.stats.trunkBvhNodes = data.trunkNodes.size();
    data.stats.allocatedBytes += data.trunks.capacity()*sizeof(TrunkCollider) +
        data.trunkOrder.capacity()*sizeof(std::uint32_t) + data.trunkNodes.capacity()*sizeof(Impl::Node);
}

const WaterWorld& CollisionWorld::water() const { return impl_->water; }

std::optional<WaterColumn> CollisionWorld::waterColumn(float x, float z) const {
    const auto surface = water().surface(x,z);
    if (!surface) return {};
    // Exclude decks above the sheet, props, and the buried shoreline margin.
    const auto bed = groundAt(x,z,std::numeric_limits<float>::lowest(),surface->height,true);
    if (!bed || bed->height >= surface->height) return {};
    return WaterColumn{*surface,bed->height};
}

CollisionWorld::~CollisionWorld() = default;
CollisionWorld::CollisionWorld(CollisionWorld&&) noexcept = default;
CollisionWorld& CollisionWorld::operator=(CollisionWorld&&) noexcept = default;

void CollisionWorld::enableWindows(Model& model) {
    auto layer=std::make_unique<WindowLayer>(model);
    if (layer->size()) impl_->windows=std::move(layer);
}
WindowLayer* CollisionWorld::windows() const { return impl_->windows.get(); }

bool CollisionWorld::clearShot(glm::vec3 origin,glm::vec3 target) const {
    if (!lineOfSight(origin,target) || water().stopsShot(origin,target)) return false;
    return !vehicles() || !vehicles()->panelHit(origin,target-origin,glm::distance(origin,target));
}
bool CollisionWorld::shootWindow(glm::vec3 origin,glm::vec3 direction,float projectionY,
                                  std::uint32_t tick,float range) const {
    return tracePellet(origin,direction,projectionY,tick,range).shattered;
}

CollisionWorld::PelletImpact CollisionWorld::tracePellet(glm::vec3 origin,glm::vec3 direction,float projectionY,
        std::optional<std::uint32_t> damageTick,float range) const {
    if (!finite(origin) || !finite(direction) || glm::length(direction)<epsilon ||
        !(range>0 && std::isfinite(range)) || !std::isfinite(projectionY)) return {};
    direction=glm::normalize(direction);
    if (auto* cars=vehicles()) {
        const auto panel=cars->panelHit(origin,direction,range);
        if (panel && lineOfSight(origin,panel->point,projectionY))
            return {{},damageTick && !water().stopsShot(origin,panel->point) && cars->breakPane(panel->car,panel->part)};
    }
    const WindowView view{origin,projectionY};
    const auto end=origin+direction*range;
    double nearest=1;
    auto* surface=impl_->pelletSurface(view,end,nearest);
    auto wall=surface ? impl_->wall(*surface) : SIZE_MAX;
    if (impl_->runtime) {
        if (const auto* inside=impl_->runtime->impl_->pelletSurface(view,end,nearest)) {
            surface=inside;
            wall=SIZE_MAX;
        }
    }
    const auto point=glm::vec3(glm::dvec3(origin)+(glm::dvec3(end)-glm::dvec3(origin))*nearest);
    if (auto* layer=windows()) {
        auto hit=layer->movedHit(view,direction,float(nearest*range));
        if (!hit && wall!=SIZE_MAX) hit=layer->wallHit(wall,point,view);
        if (hit) return {{},damageTick && hit->glass && lineOfSight(origin,hit->point,projectionY) &&
            !water().stopsShot(origin,hit->point) && layer->shatter(*hit,direction,*damageTick)};
    }
    // Trunks, door leaves and props block the pellet without receiving a decal.
    if (!surface || !surface->building || !lineOfSight(origin,point,projectionY) ||
        water().stopsShot(origin,point)) return {};
    const auto n=surface->normal;
    return {BuildingHit{point,glm::dot(direction,n)>0 ? -n : n},false};
}

std::optional<Contact> CollisionWorld::staticSurface(glm::vec3 start, glm::vec3 end) const {
    if (!finite(start) || !finite(end)) return {};
    std::optional<Contact> result;
    double nearest = 1;
    Bounds region;
    region.include(start);
    region.include(end);
    impl_->visitTriangles(region, [&](const Triangle& triangle) {
        double fraction;
        if (segmentTriangle(start, end, triangle, &fraction) && fraction <= nearest) {
            if (triangle.wall && windows() && windows()->aperture(impl_->wall(triangle),
                start+(end-start)*float(fraction),{start,windows()->projectionAt(start)})) return true;
            nearest = fraction;
            const auto normal = glm::dot(end - start, triangle.normal) > 0 ? -triangle.normal : triangle.normal;
            result = Contact{normal, start + (end - start) * float(nearest), 0, triangle.terrain, false, false,
                triangle.paintable && normal.y>=-.01f};
        }
        return true;
    });
    if (windows() && windows()->hasCutouts() && glm::length(end-start)>epsilon) {
        const auto hit=windows()->movedHit({start,windows()->projectionAt(start)},glm::normalize(end-start),
                                           float(nearest)*glm::length(end-start));
        if (hit) {
            auto n=windows()->leaf(hit->id).outward;
            if (glm::dot(n,end-start)>0) n=-n;
            result=Contact{n,hit->point,0};
        }
    }
    if (impl_->runtime) {
        const auto other = impl_->runtime->staticSurface(start, result ? result->point : end);
        if (other) return other;
    }
    return result;
}

bool CollisionWorld::lineOfSight(glm::vec3 origin, glm::vec3 target) const {
    return lineOfSight(origin,target,windows()?windows()->projectionAt(origin):1.7320508f);
}
bool CollisionWorld::lineOfSight(glm::vec3 origin, glm::vec3 target,float projectionY) const {
    return solidBarrier(origin, target, projectionY) == SightBarrier::clear;
}
SightBarrier CollisionWorld::solidBarrier(glm::vec3 origin, glm::vec3 target, float projectionY) const {
    if (!finite(origin) || !finite(target)) return SightBarrier::invalid;
    if (impl_->runtime && !impl_->runtime->lineOfSight(origin, target)) return SightBarrier::interior;
    const auto delta = target - origin;
    const float length = glm::length(delta);
    if (!std::isfinite(length)) return SightBarrier::invalid;
    if (length <= 0.002f) return SightBarrier::clear;
    const auto inset = delta * (0.001f / length);
    origin += inset;
    target -= inset;
    if (impl_->segmentBlocked(impl_->nodes, origin, target, [&](std::uint32_t i) {
        const auto& t = impl_->triangles[i];
        if (!segmentBounds(origin, target, t.bounds())) return false;
        double f;
        if (segmentTriangle(origin,target,t,&f))
            return !t.wall || !windows() || !windows()->aperture(impl_->wall(t),origin+(target-origin)*float(f),{origin,projectionY});
        // Coplanar segments can still cross or lie inside an opaque surface.
        // Avoid the more expensive distance test for ordinary ray misses.
        if (std::abs(glm::dot(origin - t.a, t.normal)) > epsilon ||
            std::abs(glm::dot(target - t.a, t.normal)) > epsilon) return false;
        const auto pair = closestSegmentTriangle(origin, target, t);
        return squareLength(pair.segment - pair.triangle) < 1e-10f;
    })) return SightBarrier::geometry;
    if (impl_->segmentBlocked(impl_->trunkNodes, origin, target, [&](std::uint32_t i) {
        const auto& c = impl_->trunks[impl_->trunkOrder[i]];
        if (!segmentBounds(origin, target, trunkBounds(c))) return false;
        const auto pair = closestSegments(origin, target, c.base + glm::vec3(0, c.radius, 0),
                                          c.base + glm::vec3(0, c.height - c.radius, 0));
        return squareLength(pair.segment - pair.triangle) <= c.radius * c.radius;
    })) return SightBarrier::trunk;
    if (windows() && windows()->hasCutouts() &&
        windows()->movedHit({origin,projectionY},delta/length,length-.002f)) return SightBarrier::window;
    // Door queries materialize current panel boxes over the segment's AABB.
    // Long diagonal rays can span much of town: let the segment-indexed wall
    // and trunk tests reject blocked sight before paying that broad-phase cost.
    if (impl_->doors && doorsBlockSight(*impl_->doors, origin, target)) return SightBarrier::door;
    for (const auto* boxes : impl_->boxLayers())
        if (boxes && boxes->blocksSight(origin, target)) return SightBarrier::prop;
    return SightBarrier::clear;
}

bool CollisionWorld::perceptionLineOfSight(glm::vec3 origin, glm::vec3 target) const {
    return perceptionBarrier(origin, target) == SightBarrier::clear;
}

SightBarrier CollisionWorld::perceptionBarrier(glm::vec3 origin, glm::vec3 target) const {
    const auto solid = solidBarrier(origin, target, windows() ? windows()->projectionAt(origin) : 1.7320508f);
    if (solid != SightBarrier::clear) return solid;
    if (impl_->shrubs && impl_->shrubs->blocksSight(origin, target)) return SightBarrier::shrub;
    if (impl_->crops && impl_->crops->blocksSight(origin, target)) return SightBarrier::crop;
    if (impl_->vehicles && impl_->vehicles->blocksSight(origin, target)) return SightBarrier::vehicle;
    return SightBarrier::clear;
}

void CollisionWorld::setShrubCover(const TreeLayer& trees) {
    impl_->shrubs = std::make_unique<ShrubCover>(trees);
}

void CollisionWorld::setCropCover(std::unique_ptr<CropCover> cover) {
    impl_->crops = std::move(cover);
}

std::vector<Contact> CollisionWorld::contacts(glm::vec3 feet, float radius, float height,
                                             float skin, float wallClearance, ContactPolicy policy) const {
    std::vector<Contact> result;
    visitContacts(feet,radius,height,skin,wallClearance,{&result,[](void* target,const Contact& contact) {
        static_cast<std::vector<Contact>*>(target)->push_back(contact); return true;
    }}, nullptr, policy);
    std::sort(result.begin(),result.end(),[](const Contact& a,const Contact& b) { return a.depth>b.depth; });
    return result;
}

std::vector<Contact> CollisionWorld::contacts(const CollisionBox& box, float skin, ContactPolicy policy) const {
    return boxContacts(box,skin,policy,{});
}

bool CollisionWorld::panelBlocked(const CollisionBox& box, MovingPanel moving) const {
    const auto hits = boxContacts(box,0,ContactPolicy::player,moving);
    return !hits.empty() && hits.front().depth > .002f;
}

std::vector<Contact> CollisionWorld::boxContacts(const CollisionBox& box, float skin, ContactPolicy policy,
                                                  MovingPanel moving) const {
    std::vector<Contact> result;
    if (!validCollisionBox(box) || !std::isfinite(skin) || skin < 0) return result;
    const auto bounds = collisionBoxBounds(box, skin);
    Bounds region; region.include(bounds.first); region.include(bounds.second);
    if (const auto* limits = mapLimits()) {
        const auto half = limits->projectedHalfExtents(box.halfExtents + skin, box.rotation);
        visitMapWalls(*limits, box.center, half, {&result, [](void* target, const Contact& contact) {
            static_cast<std::vector<Contact>*>(target)->push_back(contact);
            return true;
        }});
    }
    const auto contactTriangle=[&](const Triangle& triangle) {
        // A latched pane still belongs to the solid wall. Ignore just its
        // mounting plane when probing the first few degrees of travel.
        if (moving.window != UINT32_MAX && impl_->wall(triangle)==windows()->building(moving.window).wall) {
            const auto& w=windows()->opening(moving.window);
            if (std::abs(glm::dot(w.outward(),triangle.normal))>.999f &&
                std::abs(glm::dot(w.outward(),triangle.a-w.center))<.025f) return true;
        }
        auto contact = collisionBoxTriangleContact(box, {triangle.a, triangle.b, triangle.c}, skin);
        if (!contact) return true;
        const auto groundNormal = triangle.normal.y < 0 ? -triangle.normal : triangle.normal;
        contact->terrain = triangle.terrain;
        contact->terrainSupport = triangle.terrain && groundNormal.y > epsilon &&
            (!triangle.road || glm::dot(groundNormal, box.center - contact->point) >= -epsilon);
        result.push_back(*contact);
        return true;
    };
    impl_->visitTriangles(region,[&](const Triangle& t){ return impl_->visitMasonry(t,region,contactTriangle); });
    impl_->visitSashes(region,[&](const CollisionBox& obstacle) {
        if (auto c=collisionBoxContact(box,obstacle,skin)) result.push_back(*c);
        return true;
    },false,moving.window);
    impl_->visitTrunksIndexed(region, [&](std::uint32_t, const TrunkCollider& trunk) {
        const auto contact = collisionBoxCapsuleContact(box,
            trunk.base + glm::vec3(0, trunk.radius, 0),
            trunk.base + glm::vec3(0, trunk.height - trunk.radius, 0), trunk.radius, skin);
        if (contact) result.push_back(*contact);
        return true;
    });
    if (impl_->runtime) {
        const auto contacts = impl_->runtime->contacts(box, skin);
        result.insert(result.end(), contacts.begin(), contacts.end());
    }
    if (impl_->doors) {
        for (const auto& door : impl_->doors->colliders(bounds.first, bounds.second)) {
            if (door.door == moving.door) continue;
            auto contact = collisionBoxContact(box, {door.center, door.halfExtents, door.rotation}, skin);
            if (contact) { contact->door = true; result.push_back(*contact); }
        }
    }
    for (const auto* boxes : impl_->boxLayers())
        if (boxes) boxes->appendContacts(box, skin, result);
    if (impl_->vehicles && policy != ContactPolicy::seatedLean) impl_->vehicles->appendContacts(box,skin,result,moving.car);
    if ((policy == ContactPolicy::player || policy == ContactPolicy::zombie) && impl_->characters.box)
        impl_->characters.box(impl_->characters.context, box, skin, policy,
            {&result, [](void* target, const Contact& contact) {
                static_cast<std::vector<Contact>*>(target)->push_back(contact); return true;
            }});
    std::sort(result.begin(), result.end(), [](const Contact& a, const Contact& b) { return a.depth > b.depth; });
    return result;
}

void CollisionWorld::prepareContactCandidates(glm::vec3 minimum,glm::vec3 maximum,ContactCandidates& cache) const {
    if (cache.worldId_!=impl_->worldId ||
        glm::any(glm::lessThan(minimum,cache.minimum_)) ||
        glm::any(glm::greaterThan(maximum,cache.maximum_))) {
        zombie_profile::Timer candidateTimer(zombie_profile::Stage::contactCandidates);
        cache.worldId_=impl_->worldId;
        cache.minimum_=minimum-glm::vec3(.5f);
        cache.maximum_=maximum+glm::vec3(.5f);
        cache.triangleCount_=cache.trunkCount_=0;
        cache.trianglesComplete_=cache.trunksComplete_=true;
        cache.walkingBounds_=false;
        Bounds patch; patch.low=cache.minimum_; patch.high=cache.maximum_;
        // DoorLayer discovers potential hinge sweeps, not only current panel
        // overlaps. An empty patch therefore stays door-free across activation
        // and opening, while nearby panels still receive live pose queries.
        cache.doorFree_=!impl_->doors || impl_->doors->colliders(patch.low,patch.high).empty();
        impl_->visitTriangles(patch,[&](const Triangle& triangle) {
            if (cache.triangleCount_==cache.triangles_.size()) {
                cache.trianglesComplete_=false; return false;
            }
            cache.triangles_[cache.triangleCount_++]=std::uint32_t(&triangle-impl_->triangles.data());
            return true;
        });
        impl_->visitTrunksIndexed(patch,[&](std::uint32_t id,const TrunkCollider&) {
            if (cache.trunkCount_==cache.trunks_.size()) {
                cache.trunksComplete_=false; return false;
            }
            cache.trunks_[cache.trunkCount_++]=id;
            return true;
        });
    }
}

void CollisionWorld::prepareWalkingBounds(ContactCandidates& cache) const {
    cache.terrainCeiling_=cache.otherCeiling_=std::numeric_limits<float>::lowest();
    for (std::size_t i=0;i<cache.triangleCount_;++i) {
        const auto& triangle=impl_->triangles[cache.triangles_[i]];
        const float top=clippedHeight(triangle,cache.minimum_,cache.maximum_);
        auto& ceiling=triangle.terrain && !triangle.road && std::abs(triangle.normal.y)>epsilon
            ?cache.terrainCeiling_:cache.otherCeiling_;
        ceiling=std::max(ceiling,top);
    }
    cache.walkingBounds_=true;
}

std::uint64_t CollisionWorld::identity() const { return impl_->worldId; }

bool CollisionWorld::walkingRegionClear(float feetY,float radius,float skin,float wallClearance,ContactCandidates& cache) const {
    if (!cache.trianglesComplete_) return false;
    if (!cache.walkingBounds_) prepareWalkingBounds(cache);
    const float scale=std::max({1.f,std::abs(cache.minimum_.x),std::abs(cache.minimum_.y),std::abs(cache.minimum_.z),
                                std::abs(cache.maximum_.x),std::abs(cache.maximum_.y),std::abs(cache.maximum_.z)});
    const float error=16*std::numeric_limits<float>::epsilon()*scale;
    // Every possible overlapping triangle point has separation Y >= .72 of
    // reach: its upward normal exceeds walking's .707 support threshold.
    // Non-terrain/road faces additionally stay entirely below the feet.
    return error<radius*.1f && skin<=.002f && radius>=.1f &&
        radius>=.72f*(radius+skin+wallClearance)+error &&
        cache.terrainCeiling_<=feetY+radius-.72f*(radius+skin)-error &&
        cache.otherCeiling_<=feetY-error;
}

bool CollisionWorld::simpleTravelerClear(glm::vec3 start,glm::vec3 end,float radius,float height,
                                         ContactCandidates& cache) const {
    zombie_profile::Timer timer(zombie_profile::Stage::contacts);
    using Reject=zombie_profile::TravelerSceneReject;
    const auto reject=[](Reject reason) {
        if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->travelerSceneRejects[std::size_t(reason)];
        return false;
    };
    if (!finite(start) || !finite(end) || !std::isfinite(radius) || !std::isfinite(height) || radius<=0 || height<2*radius)
        return reject(Reject::invalid);
    if (impl_->runtime) {
        ContactCandidates runtimeCandidates;
        if (!impl_->runtime->simpleTravelerClear(start, end, radius, height, runtimeCandidates)) return false;
    }
    constexpr float skin=.002f,wallClearance=.05f;
    const float reach=radius+skin;
    Bounds region;
    region.include(glm::min(start,end)-glm::vec3(reach+wallClearance,skin+wallClearance,reach+wallClearance));
    region.include(glm::max(start,end)+glm::vec3(reach+wallClearance,height+skin+wallClearance,reach+wallClearance));
    if (const auto* limits = mapLimits(); limits &&
        (!limits->contains(start, reach+wallClearance) || !limits->contains(end, reach+wallClearance)))
        return reject(Reject::wall);
    prepareContactCandidates(region.low,region.high,cache);
    // Geometry close to live interactions keeps the existing full solver.
    if (!cache.doorFree_ || !impl_->visitSashes(region,[](const CollisionBox&){return false;},
                                                impl_->windows && impl_->windows->blocksWalkingHeight(height)))
        return reject(Reject::door);
    if (!cache.trianglesComplete_) return reject(Reject::triangleCapacity);
    if (!cache.trunksComplete_) return reject(Reject::trunkCapacity);
    if (impl_->mayHitProps(region)) {
        for (const auto* boxes : impl_->boxLayers()) if (boxes) {
            zombie_profile::Timer propTimer(zombie_profile::Stage::contactProps);
            if (!boxes->query(region.low,region.high).empty()) return reject(Reject::box);
        }
        if (impl_->vehicles && impl_->vehicles->overlaps(region.low,region.high)) return reject(Reject::vehicle);
    }
    const glm::dvec2 from(start.x,start.z),to(end.x,end.z);
    const auto pointDistance=[](glm::dvec2 p,glm::dvec2 a,glm::dvec2 b) {
        const auto d=b-a; const double length=glm::dot(d,d);
        const auto closest=a+d*(length>0?glm::clamp(glm::dot(p-a,d)/length,0.,1.):0.);
        return glm::dot(p-closest,p-closest);
    };
    const auto cross=[](glm::dvec2 a,glm::dvec2 b) { return a.x*b.y-a.y*b.x; };
    const auto segmentDistance=[&](glm::dvec2 a,glm::dvec2 b) {
        const auto d=to-from,e=b-a; const double denominator=cross(d,e);
        if (std::abs(denominator)>1e-12) {
            const double t=cross(a-from,e)/denominator,u=cross(a-from,d)/denominator;
            if (t>=0 && t<=1 && u>=0 && u<=1) return 0.;
        }
        return std::min({pointDistance(from,a,b),pointDistance(to,a,b),pointDistance(a,from,to),pointDistance(b,from,to)});
    };
    {
    zombie_profile::Timer triangleTimer(zombie_profile::Stage::contactTriangles);
    const float feetY=std::min(start.y,end.y);
    if (!walkingRegionClear(feetY,radius,skin,wallClearance,cache)) {
        for (std::size_t i=0;i<cache.triangleCount_;++i) {
            const auto& t=impl_->triangles[cache.triangles_[i]];
            if (!t.bounds().intersects(region)) continue;
            const float top=clippedHeight(t,region.low,region.high);
            if (top<feetY-.01f) continue;
            if (t.terrain && !t.road && std::abs(t.normal.y)>epsilon &&
                top<feetY+radius-.75f*reach-.01f) continue;
            // Steep faces become conservative horizontal wall segments. The
            // third vertex's offset inflates the segment to cover the complete
            // projected triangle; unusual floors/ramps retain full collision.
            if (std::abs(t.normal.y)>.25f) return reject(Reject::surface);
            std::array<glm::dvec2,3> v{{{t.a.x,t.a.z},{t.b.x,t.b.z},{t.c.x,t.c.z}}};
            if (glm::dot(v[1]-v[0],v[1]-v[0])<glm::dot(v[2]-v[0],v[2]-v[0])) std::swap(v[1],v[2]);
            if (glm::dot(v[1]-v[0],v[1]-v[0])<glm::dot(v[2]-v[1],v[2]-v[1])) std::swap(v[0],v[2]);
            const double inflation=std::sqrt(pointDistance(v[2],v[0],v[1]));
            const double clearance=reach+(t.wall?wallClearance:0)+inflation+.001;
            if (segmentDistance(v[0],v[1])<=clearance*clearance) return reject(Reject::wall);
        }
    }
    }
    {
    zombie_profile::Timer trunkTimer(zombie_profile::Stage::contactTrunks);
    for (std::size_t i=0;i<cache.trunkCount_;++i) {
        const auto& t=impl_->trunks[cache.trunks_[i]];
        if (!trunkBounds(t).intersects(region)) continue;
        const double clearance=reach+t.radius+.001;
        if (pointDistance({t.base.x,t.base.z},from,to)<=clearance*clearance) return reject(Reject::trunk);
    }
    }
    if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->simpleTravelerClears;
    return true;
}

void CollisionWorld::visitContacts(glm::vec3 feet,float radius,float height,float skin,
                                  float wallClearance,ContactVisitor visitor,ContactCandidates* cache,ContactPolicy policy) const {
    zombie_profile::Timer timer(zombie_profile::Stage::contacts);
    if (!finite(feet) || radius <= 0 || height < radius * 2 || skin < 0 || wallClearance < 0 || !visitor.receive) return;
    const float reach = radius + skin;
    const glm::vec3 p = feet + glm::vec3(0, radius, 0), q = feet + glm::vec3(0, height - radius, 0);
    Bounds region; region.include(p - glm::vec3(reach)); region.include(q + glm::vec3(reach));
    auto wallRegion = region;
    wallRegion.low -= glm::vec3(wallClearance);
    wallRegion.high += glm::vec3(wallClearance);
    if (const auto* limits = mapLimits(); limits &&
        !visitMapWalls(*limits, (p+q)*.5f, glm::vec2(reach+wallClearance), visitor)) return;
    // The static triangles already have doorways. A standing zombie cannot
    // traverse standard windows, but can touch a leaf swung into the room.
    const bool zombieWalk=policy==ContactPolicy::zombie || policy==ContactPolicy::zombieEnvironment;
    const float doorPadding = zombieWalk ? zombieDoorPadding : 0.f;
    if (cache) {
        const auto margin = glm::vec3(std::max(0.f, doorPadding - wallClearance));
        prepareContactCandidates(wallRegion.low - margin, wallRegion.high + margin, *cache);
    }
    const bool solidWindows=zombieWalk && impl_->windows && impl_->windows->blocksWalkingHeight(height);
    const auto contactTriangle=[&](const Triangle& t) {
        const float triangleReach = reach + (t.wall ? wallClearance : 0.f);
        if (capsuleProjectionMiss(p, q, t, triangleReach)) return true;
        const auto pair = closestSegmentTriangle(p, q, t);
        const auto separation = pair.segment - pair.triangle;
        const float squared = squareLength(separation);
        if (squared >= triangleReach * triangleReach) return true;
        const float distance = std::sqrt(std::max(squared, 0.0f));
        auto normal = t.normal;
        if (distance > 1e-6f) normal = separation / distance;
        else if (glm::dot((p + q) * 0.5f - t.a, normal) < 0) normal = -normal;
        const auto groundNormal = t.normal.y < 0 ? -t.normal : t.normal;
        const bool terrainSupport = t.terrain && groundNormal.y > epsilon &&
            (!t.road || glm::dot(groundNormal, feet - pair.triangle) >= -epsilon);
        return visitor({normal, pair.triangle, triangleReach - distance, t.terrain, terrainSupport});
    };
    {
    zombie_profile::Timer triangleTimer(zombie_profile::Stage::contactTriangles);
    const auto visitTriangle=[&](const Triangle& t) {
        return solidWindows ? contactTriangle(t) : impl_->visitMasonry(t,wallRegion,contactTriangle);
    };
    bool supportOnly=false;
    if ((policy==ContactPolicy::walking || zombieWalk) && cache && cache->trianglesComplete_) {
        supportOnly=walkingRegionClear(feet.y,radius,skin,wallClearance,*cache);
        if (supportOnly && zombie_profile::activeProfile) ++zombie_profile::activeProfile->walkingRegionReuses;
    }
    if (!supportOnly) {
    if (cache && cache->trianglesComplete_) {
        for (std::size_t i=0;i<cache->triangleCount_;++i) {
            const auto& triangle=impl_->triangles[cache->triangles_[i]];
            if (triangle.bounds().intersects(wallRegion) && !visitTriangle(triangle)) return;
        }
    } else if (!impl_->visitTriangles(wallRegion,visitTriangle)) return;
    }
    }
    if (!impl_->visitSashes(region,[&](const CollisionBox& box) {
        auto contact=collisionBoxCapsuleContact(box,p,q,reach);
        if (!contact) return true;
        contact->normal=-contact->normal;
        return visitor(*contact);
    },solidWindows)) return;
    const auto visitTrunk=[&](std::uint32_t,const TrunkCollider& trunk) {
        const float low = trunk.base.y + trunk.radius;
        const float high = trunk.base.y + trunk.height - trunk.radius;
        // Parallel vertical segments have a direct interval solution, avoiding
        // cancellation in a general segment/segment test for very tall trees.
        float playerY, trunkY;
        if (q.y < low) { playerY = q.y; trunkY = low; }
        else if (p.y > high) { playerY = p.y; trunkY = high; }
        else { playerY = trunkY = std::max(p.y, low); }
        const glm::vec3 separation(feet.x - trunk.base.x, playerY - trunkY, feet.z - trunk.base.z);
        const float combinedRadius = reach + trunk.radius;
        const float squared = squareLength(separation);
        if (squared >= combinedRadius * combinedRadius) return true;
        const float distance = std::sqrt(std::max(0.0f, squared));
        // An exactly coincident pair of axes has no unique radial normal.
        // A deterministic horizontal direction depenetrates without lifting.
        const auto normal = distance > 1e-6f ? separation / distance : glm::vec3(1, 0, 0);
        const glm::vec3 point = glm::vec3(trunk.base.x, trunkY, trunk.base.z) + normal * trunk.radius;
        return visitor({normal, point, combinedRadius - distance});
    };
    {
    zombie_profile::Timer trunkTimer(zombie_profile::Stage::contactTrunks);
    if (cache && cache->trunksComplete_) {
        for (std::size_t i=0;i<cache->trunkCount_;++i) {
            const auto id=cache->trunks_[i];
            const auto& trunk=impl_->trunks[id];
            if (trunkBounds(trunk).intersects(region) && !visitTrunk(id,trunk)) return;
        }
    } else if (!impl_->visitTrunksIndexed(region,visitTrunk)) return;
    }
    if (impl_->runtime) {
        struct Forward { ContactVisitor visitor; bool stopped = false; } forward{visitor};
        impl_->runtime->visitContacts(feet, radius, height, skin, wallClearance,
            {&forward, [](void* context, const Contact& contact) {
                auto& state = *static_cast<Forward*>(context);
                if (!state.visitor(contact)) { state.stopped = true; return false; }
                return true;
            }}, nullptr, policy);
        if (forward.stopped) return;
    }
    // Keep dynamic source order. A blocker can stop the query before we
    // expand the next compound prop or query the next layer.
    std::vector<Contact> dynamic;
    if (impl_->doors && (!cache || !cache->doorFree_)) {
        zombie_profile::Timer doorTimer(zombie_profile::Stage::contactDoors);
        appendDoorContacts(*impl_->doors,feet,radius,height,skin + doorPadding,dynamic);
        for (const auto& contact:dynamic) if (!visitor(contact)) return;
        dynamic.clear();
    }
    // Cover both layer queries. Boxes add (height + skin) to feet, while
    // vehicles add them separately. The capsule axis bounds can round inward.
    Bounds props{feet - glm::vec3(reach, skin, reach), feet + glm::vec3(reach, height + skin, reach)};
    props.high.y = std::max(props.high.y, feet.y + height + skin);
    if (impl_->mayHitProps(props)) {
        for (const auto* boxes : impl_->boxLayers()) if (boxes) {
            zombie_profile::Timer propTimer(zombie_profile::Stage::contactProps);
            if (!boxes->visitContacts(feet,radius,height,skin,visitor)) return;
        }
        if (impl_->vehicles && policy != ContactPolicy::seatedLean) {
            impl_->vehicles->appendContacts(feet,radius,height,skin,dynamic);
            for (const auto& contact:dynamic) if (!visitor(contact)) return;
        }
    }
    if ((policy == ContactPolicy::player || policy == ContactPolicy::zombie) && impl_->characters.capsule)
        impl_->characters.capsule(impl_->characters.context, feet, radius, height, skin, policy, visitor);
}

std::optional<GroundHit> CollisionWorld::groundAt(float x, float z, float minY, float maxY, bool terrainOnly) const {
    return queryGround(x, z, minY, maxY, terrainOnly, false);
}

std::optional<GroundHit> CollisionWorld::staticGroundAt(float x, float z, float minY, float maxY) const {
    return queryGround(x,z,minY,maxY,false,true,nullptr,false);
}

std::optional<GroundHit> CollisionWorld::walkingGroundAt(float x, float z, float minY, float maxY,
                                                           WalkingGroundCache* cache) const {
    return queryGround(x, z, minY, maxY, false, true, cache);
}

std::optional<GroundHit> CollisionWorld::queryGround(float x, float z, float minY, float maxY,
                                                    bool terrainOnly, bool foundationCaps,
                                                    WalkingGroundCache* cache, bool includeBoxes) const {
    zombie_profile::Timer timer(zombie_profile::Stage::ground);
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(minY) || !std::isfinite(maxY) || minY > maxY) return std::nullopt;
    Bounds region; region.include({x - epsilon, minY, z - epsilon}); region.include({x + epsilon, maxY, z + epsilon});
    std::optional<GroundHit> result;
    {
    zombie_profile::Timer staticTimer(zombie_profile::Stage::groundStatic);
    const auto consider = [&](const Triangle& t) {
        if (terrainOnly && !t.terrain) return;
        auto normal = t.normal;
        if ((t.terrain || (foundationCaps && t.foundation)) && normal.y < 0) normal = -normal;
        if (normal.y <= 1e-4f) return;
        float y;
        if (!triangleHeightAtXZ(t.a, t.b, t.c, x, z, y) || y < minY - epsilon || y > maxY + epsilon) return;
        if (!result || y > result->height) result = GroundHit{y, normal, t.terrain};
    };
    if (cache) {
        if (cache->worldId_ != impl_->worldId ||
            x < cache->minimum_.x || x > cache->maximum_.x ||
            z < cache->minimum_.y || z > cache->maximum_.y) {
            cache->worldId_ = impl_->worldId;
            cache->minimum_ = glm::vec2(x, z) - .5f;
            cache->maximum_ = glm::vec2(x, z) + .5f;
            cache->count_ = 0;
            cache->complete_ = true;
            Bounds patch;
            patch.include({cache->minimum_.x - epsilon, std::numeric_limits<float>::lowest(), cache->minimum_.y - epsilon});
            patch.include({cache->maximum_.x + epsilon, std::numeric_limits<float>::max(), cache->maximum_.y + epsilon});
            impl_->query(patch, [&](const Triangle& t) {
                auto normal = t.normal;
                if ((t.terrain || t.foundation) && normal.y < 0) normal = -normal;
                if (normal.y <= 1e-4f) return;
                if (cache->count_ == cache->triangles_.size()) { cache->complete_ = false; return; }
                cache->triangles_[cache->count_++] = static_cast<std::uint32_t>(&t - impl_->triangles.data());
            });
        }
        if (cache->complete_) {
            // Keep the BVH traversal order so equal-height seam ties retain the
            // same normal/terrain classification as the uncached query.
            for (std::size_t i = 0; i < cache->count_; ++i) {
                const auto& triangle = impl_->triangles[cache->triangles_[i]];
                if (triangle.bounds().intersects(region)) consider(triangle);
            }
        } else impl_->query(region, consider);
    } else impl_->query(region, consider);
    }
    if (!terrainOnly && impl_->runtime) {
        const auto support = impl_->runtime->queryGround(x, z, minY, maxY, false, foundationCaps, nullptr, false);
        if (support && (!result || support->height > result->height)) result = support;
    }
    if (!includeBoxes || terrainOnly || !impl_->mayHitProps(region)) return result;
    for (const auto* boxes : impl_->boxLayers()) if (boxes) {
        zombie_profile::Timer propTimer(zombie_profile::Stage::groundProps);
        const auto box = boxes->groundAt(x, z, minY, maxY);
        if (box && (!result || box->height > result->height)) result = box;
    }
    if (impl_->vehicles) {
        const auto car=impl_->vehicles->groundAt(x,z,minY,maxY);
        if (car && (!result || car->height>result->height)) result=car;
    }
    return result;
}

bool CollisionWorld::insideBuilding(glm::vec3 feet, float radius, float height) const {
    if (impl_->triangles.empty() || !finite(feet) || radius <= 0 || height < radius * 2) return false;
    Bounds column;
    column.include({feet.x - epsilon, impl_->bounds.low.y - 1, feet.z - epsilon});
    column.include({feet.x + epsilon, impl_->bounds.high.y + 1, feet.z + epsilon});
    std::map<int, std::vector<float>> crossings;
    bool insideNamed = false;
    impl_->query(column, [&](const Triangle& t) {
        if (t.group < 0) return;
        const auto& group = impl_->groups[static_cast<std::size_t>(t.group)];
        if (feet.y >= group.bounds.high.y - epsilon || feet.y + height <= group.bounds.low.y + epsilon) return;
        float y;
        if (!triangleHeightAtXZ(t.a, t.b, t.c, feet.x, feet.z, y)) return;
        // Generated roofs triangulate the actual footprint, including holes;
        // their projection therefore preserves concavities and courtyards.
        if (group.namedBuilding && t.roof && feet.y + radius < y - epsilon &&
            feet.y + height - radius > group.bounds.low.y + epsilon) insideNamed = true;
        crossings[t.group].push_back(y);
    });
    if (insideNamed) return true;
    for (auto& item : crossings) {
        auto& values = item.second;
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end(), [](float a, float b) { return std::abs(a - b) < 1e-4f; }), values.end());
        // Closed generic meshes use even/odd vertical crossings. Open meshes
        // remain surfaces; they are never expanded into arbitrary solid boxes.
        if (values.size() % 2 != 0) continue;
        for (std::size_t i = 0; i + 1 < values.size(); i += 2) {
            if (feet.y + radius < values[i + 1] - epsilon && feet.y + height - radius > values[i] + epsilon) return true;
        }
    }
    return false;
}

std::optional<glm::vec3> CollisionWorld::findSpawn(glm::vec3 preferredEye, float eyeHeight,
    float radius, float height, float maxSlopeDegrees) const {
    if (impl_->triangles.empty() || !finite(preferredEye) || radius <= 0 || height < radius * 2) return std::nullopt;
    const float slopeCosine = std::cos(glm::radians(glm::clamp(maxSlopeDegrees, 0.0f, 89.0f)));
    const float minimumY = impl_->bounds.low.y - height - 1;
    const float maximumY = impl_->bounds.high.y + height + 1;
    const auto attempt = [&](float x, float z, float ceiling, bool terrainOnly) -> std::optional<glm::vec3> {
        const auto ground = groundAt(x, z, minimumY, ceiling, terrainOnly);
        if (!ground || ground->normal.y < slopeCosine) return std::nullopt;
        glm::vec3 feet(x, ground->height + radius * (1 / ground->normal.y - 1) + 0.01f, z);
        if (insideBuilding(feet, radius, height)) return std::nullopt;
        for (const auto& contact : contacts(feet, radius, height)) if (contact.depth > 0.005f) return std::nullopt;
        return feet;
    };
    const auto nearby = [&](glm::vec3 center, float ceiling, bool terrainOnly) -> std::optional<glm::vec3> {
        if (const auto hit = attempt(center.x, center.z, ceiling, terrainOnly)) return hit;
        for (float distance : {1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f}) {
            for (int direction = 0; direction < 24; ++direction) {
                const float angle = direction * (6.28318530718f / 24);
                if (const auto hit = attempt(center.x + distance * std::cos(angle), center.z + distance * std::sin(angle), ceiling, terrainOnly)) return hit;
            }
        }
        return std::nullopt;
    };
    const float preferredCeiling = std::min(maximumY, std::max(minimumY, preferredEye.y - eyeHeight + 0.4f));
    if (const auto hit = nearby(preferredEye, preferredCeiling, impl_->hasTerrain)) return hit;
    // A camera below the surface or far outside the scene still gets a valid
    // ground spawn; the scene center is only a fallback after the local search.
    if (const auto hit = nearby(preferredEye, maximumY, impl_->hasTerrain)) return hit;
    const auto center = (impl_->bounds.low + impl_->bounds.high) * 0.5f;
    if (const auto hit = nearby(center, maximumY, impl_->hasTerrain)) return hit;
    for (int z = 1; z < 16; ++z) for (int x = 1; x < 16; ++x) {
        const auto p = glm::mix(impl_->bounds.low, impl_->bounds.high, glm::vec3(x / 16.0f, 0, z / 16.0f));
        if (const auto hit = attempt(p.x, p.z, maximumY, impl_->hasTerrain)) return hit;
    }
    if (impl_->hasTerrain) return nearby(center, maximumY, false);
    return std::nullopt;
}

std::vector<glm::vec3> CollisionWorld::debugLines(glm::vec3 near, float distance) const {
    std::vector<glm::vec3> result;
    if (!finite(near) || distance <= 0) return result;
    Bounds region; region.include(near - glm::vec3(distance)); region.include(near + glm::vec3(distance));
    std::vector<int> groups;
    impl_->query(region, [&](const Triangle& t) {
        if (result.size() < 30000) result.insert(result.end(), {t.a, t.b, t.b, t.c, t.c, t.a});
        if (t.group >= 0 && impl_->groups[static_cast<std::size_t>(t.group)].namedBuilding) groups.push_back(t.group);
    });
    std::sort(groups.begin(), groups.end());
    groups.erase(std::unique(groups.begin(), groups.end()), groups.end());
    for (const auto group : groups) appendBox(result, impl_->groups[static_cast<std::size_t>(group)].bounds);
    const auto trunkLimit = result.size() + 30000;
    impl_->queryTrunks(region, [&](const TrunkCollider& trunk) {
        if (result.size() < trunkLimit) appendTrunk(result, trunk);
    });
    if (impl_->doors) {
        const auto doors = doorCollisionDebugLines(*impl_->doors, region.low, region.high);
        result.insert(result.end(), doors.begin(), doors.end());
    }
    if (impl_->runtime) {
        const auto lines = impl_->runtime->debugLines(near, distance);
        result.insert(result.end(), lines.begin(), lines.end());
    }
    for (const auto* boxes : impl_->boxLayers()) if (boxes) {
        const auto lines = boxes->debugLines(region.low, region.high);
        result.insert(result.end(), lines.begin(), lines.end());
    }
    return result;
}

const CollisionStats& CollisionWorld::stats() const { return impl_->stats; }
const std::vector<CrawlOpening>& CollisionWorld::crawlOpenings() const { return impl_->crawlOpenings; }
const DoorLayer* CollisionWorld::doors() const { return impl_->doors; }
std::vector<DoorwayAperture> CollisionWorld::nearbyDoorways(glm::vec3 feet, float range) const {
    std::vector<DoorwayAperture> result;
    if (!finite(feet) || !std::isfinite(range) || range <= 0) return result;
    if (impl_->doors) {
        const auto extent = glm::vec3(range, 1.8f, range);
        for (const auto& collider : impl_->doors->colliders(feet - extent, feet + extent)) {
            const auto& panel = impl_->doors->panel(collider.door);
            const float angle = std::abs(impl_->doors->angle(collider.door));
            result.push_back({identity(), collider.door, panel.center,
                glm::cross(glm::vec3(0, 1, 0), panel.outward), panel.outward,
                panel.halfExtents.x * 2, panel.center.y - panel.halfExtents.y,
                panel.center.y + panel.halfExtents.y,
                angle >= glm::radians(80.f),
                impl_->doors->restraint(collider.door).broken ? std::optional{angle} : std::nullopt});
        }
    }
    if (impl_->runtime) {
        auto runtime = impl_->runtime->nearbyDoorways(feet, range);
        result.insert(result.end(), runtime.begin(), runtime.end());
    }
    return result;
}

bool CollisionWorld::empty() const {
    for (const auto* boxes : impl_->boxLayers())
        if (boxes && boxes->count()) return false;
    return !impl_->enclosed && (!impl_->runtime || impl_->runtime->empty()) && impl_->triangles.empty() && impl_->trunks.empty() &&
           (!impl_->doors || impl_->doors->count() == 0) &&
           (!impl_->vehicles || impl_->vehicles->count() == 0) && !impl_->characters.context;
}
void CollisionWorld::setRuntimeGeometry(const Model& model) {
    auto replacement = model.draws.empty() ? nullptr : std::make_unique<CollisionWorld>(model);
    impl_->runtime = std::move(replacement);
    ++impl_->runtimeRevision;
    impl_->worldId = nextWorldId.fetch_add(1, std::memory_order_relaxed);
}
const CollisionWorld* CollisionWorld::runtimeGeometry() const { return impl_->runtime.get(); }
std::uint64_t CollisionWorld::runtimeRevision() const { return impl_->runtimeRevision; }
void CollisionWorld::setVehicles(VehicleLayer* vehicles) {
    impl_->vehicles = vehicles;
    impl_->refreshPropWorld();
}
VehicleLayer* CollisionWorld::vehicles() const { return impl_->vehicles; }
void CollisionWorld::setCharacterContacts(CharacterContactSource source) { impl_->characters = source; }
BoxLayer* CollisionWorld::boxes() const { return impl_->boxes; }

std::optional<CollisionWorld::FenceLip> CollisionWorld::fenceLip(glm::vec3 face, glm::vec3 tangent) const {
    // Intersect edges at the palm, since a sloping span can extend many
    // metres either side and its tallest vertex may be far uphill.
    Bounds region;
    region.include(face - glm::vec3(.05f));
    region.include(face + glm::vec3(.05f, 2.5f, .05f));
    std::optional<FenceLip> result;
    impl_->visitTriangles(region, [&](const Triangle& t) {
        if (t.group < 0 || !impl_->groups[t.group].fence) return true;
        const auto edge = [&](glm::vec3 a, glm::vec3 b) {
            const float length = glm::dot(b-a, tangent);
            if (std::abs(length) < .0001f) return;
            const float u = glm::dot(face-a, tangent) / length;
            if (u < 0 || u > 1) return;
            const auto offset = glm::mix(a,b,u) - face;
            if (std::hypot(offset.x,offset.z) > .035f || offset.y < 0) return;
            const float y = face.y + offset.y;
            if (!result || y > result->height) result = FenceLip{y, impl_->groups[t.group].wire};
        };
        edge(t.a,t.b); edge(t.b,t.c); edge(t.c,t.a);
        return true;
    });
    return result;
}

void CollisionWorld::setBoxes(BoxLayer* boxes) {
    impl_->boxes = boxes;
    impl_->refreshPropWorld();
}
void CollisionWorld::setItemBoxes(BoxLayer* boxes) {
    impl_->itemBoxes = boxes;
    impl_->refreshPropWorld();
}
void CollisionWorld::pushBoxes(glm::vec3 feet, float radius, float height, glm::vec3 velocity, float dt) const {
    for (auto* boxes : impl_->boxLayers())
        if (boxes) boxes->push(feet, radius, height, velocity, dt);
}
void CollisionWorld::pushBoxes(const CollisionBox& box, glm::vec3 velocity, float dt) const {
    for (auto* boxes : impl_->boxLayers())
        if (boxes) boxes->push(box, velocity, dt);
}
std::vector<StaticCollisionFace> CollisionWorld::staticFaces(glm::vec3 minimum, glm::vec3 maximum, bool includeRuntime) const {
    std::vector<StaticCollisionFace> result;
    if (!finite(minimum) || !finite(maximum) || glm::any(glm::greaterThan(minimum, maximum))) return result;
    Bounds region; region.include(minimum); region.include(maximum);
    impl_->query(region, [&](const Triangle& t) {
        result.push_back(impl_->staticFace(t));
    });
    if (includeRuntime && impl_->runtime) {
        for (auto face : impl_->runtime->staticFaces(minimum, maximum)) {
            face.index += impl_->triangles.size(); result.push_back(face);
        }
    }
    return result;
}

std::optional<Contact> CollisionWorld::trunkContact(glm::vec3 center, float radius) const {
    if (!finite(center) || !std::isfinite(radius) || radius <= 0) return std::nullopt;
    const auto minimum = center - glm::vec3(radius), maximum = center + glm::vec3(radius);
    if (!finite(minimum) || !finite(maximum)) return std::nullopt;
    Bounds region; region.include(minimum); region.include(maximum);
    std::optional<Contact> result;
    impl_->queryTrunks(region, [&](const TrunkCollider& trunk) {
        const glm::vec3 axis(trunk.base.x,
            std::clamp(center.y, trunk.base.y + trunk.radius, trunk.base.y + trunk.height - trunk.radius), trunk.base.z);
        const auto separation = center - axis;
        const float distanceSquared = squareLength(separation), reach = radius + trunk.radius;
        if (distanceSquared >= reach * reach) return;
        const float distance = std::sqrt(distanceSquared), depth = reach - distance;
        if (result && result->depth >= depth) return;
        const auto normal = distance > 1e-6f ? separation / distance : glm::vec3(1, 0, 0);
        result = Contact{normal, axis + normal * trunk.radius, depth};
    });
    return result;
}

std::size_t CollisionWorld::nearbyTrunks(glm::vec3 feet, float agentHeight, float range,
                                        NearbyTrunk* output, std::size_t capacity,
                                        bool& overflow, TrunkCandidates* cache) const {
    zombie_profile::Timer timer(zombie_profile::Stage::steeringTrunks);
    overflow = false;
    if (!finite(feet) || !std::isfinite(agentHeight) || agentHeight <= 0 ||
        !std::isfinite(range) || range < 0) return 0;
    const auto minimum = feet - glm::vec3(range, 0, range);
    const auto maximum = feet + glm::vec3(range, agentHeight, range);
    if (!finite(minimum) || !finite(maximum)) return 0;
    if (!output) capacity = 0;
    Bounds region;
    region.include(minimum);
    region.include(maximum);
    if (cache && (cache->worldId_!=impl_->worldId ||
        glm::any(glm::lessThan(region.low,cache->minimum_)) ||
        glm::any(glm::greaterThan(region.high,cache->maximum_)))) {
        zombie_profile::Timer candidateTimer(zombie_profile::Stage::steeringCandidates);
        cache->worldId_=impl_->worldId;
        cache->minimum_=region.low-glm::vec3(.5f);
        cache->maximum_=region.high+glm::vec3(.5f);
        cache->count_=0; cache->complete_=true;
        Bounds patch; patch.low=cache->minimum_; patch.high=cache->maximum_;
        impl_->visitTrunksIndexed(patch,[&](std::uint32_t id,const TrunkCollider&) {
            if (cache->count_==cache->trunks_.size()) {
                cache->complete_=false; return false;
            }
            cache->trunks_[cache->count_++]=id;
            return true;
        });
    }
    std::size_t written = 0;
    const auto append=[&](std::uint32_t id, const TrunkCollider& trunk) {
        // Double precision keeps range tests finite even for large valid floats.
        const double dx = double(feet.x) - trunk.base.x;
        const double dz = double(feet.z) - trunk.base.z;
        const double reach = double(range) + trunk.radius;
        if (dx * dx + dz * dz > reach * reach) return;
        if (written < capacity) output[written++] = NearbyTrunk{id, trunk};
        else overflow = true;
    };
    if (cache && cache->complete_) {
        for (std::size_t i=0;i<cache->count_;++i) {
            const auto id=cache->trunks_[i];
            const auto& trunk=impl_->trunks[id];
            if (trunkBounds(trunk).intersects(region)) append(id,trunk);
        }
    } else impl_->queryTrunksIndexed(region,append);
    return written;
}

}  // namespace viewer

namespace viewer {
std::vector<std::pair<std::size_t, TrunkCollider>> CollisionWorld::staticTrunks(glm::vec3 minimum, glm::vec3 maximum) const {
    std::vector<std::pair<std::size_t,TrunkCollider>> result;
    if (!finite(minimum) || !finite(maximum) || glm::any(glm::greaterThan(minimum,maximum))) return result;
    Bounds region; region.include(minimum); region.include(maximum);
    impl_->queryTrunksIndexed(region,[&](std::uint32_t id,const TrunkCollider& trunk) { result.emplace_back(id,trunk); });
    return result;
}
} // namespace viewer
