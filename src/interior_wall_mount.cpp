#include "interior_wall_mount.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace viewer {
namespace {
using Triangle = std::array<glm::vec2,3>;
struct Edge { glm::vec2 a, b; bool internal = false; };
struct Wall { float depth; std::vector<Triangle> triangles; };

float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y-a.y*b.x; }
bool same(glm::vec2 a, glm::vec2 b) { return glm::dot(a-b,a-b) < 1e-8f; }
bool contains(const Triangle& triangle, glm::vec2 p) {
    for (std::size_t i=0;i<triangle.size();++i)
        if (cross(triangle[(i+1)%3]-triangle[i],p-triangle[i]) < -1e-5f) return false;
    return true;
}
bool crossesInterior(const Edge& edge, glm::vec2 half) {
    const auto delta = edge.b-edge.a;
    float first=0, last=1;
    for (int axis=0;axis<2;++axis) {
        if (std::abs(delta[axis]) < 1e-7f) {
            if (std::abs(edge.a[axis]) > half[axis]) return false;
        } else {
            float low=(-half[axis]-edge.a[axis])/delta[axis], high=(half[axis]-edge.a[axis])/delta[axis];
            if (low>high) std::swap(low,high);
            first=std::max(first,low); last=std::min(last,high);
        }
    }
    return first<=last;
}
bool covers(const Wall& wall, glm::vec2 half) {
    for (const auto corner : std::array<glm::vec2,4>{{-half,{-half.x,half.y},half,{half.x,-half.y}}})
        if (std::none_of(wall.triangles.begin(),wall.triangles.end(),[&](const auto& triangle) { return contains(triangle,corner); }))
            return false;
    std::vector<Edge> edges;
    for (const auto& triangle : wall.triangles) for (std::size_t i=0;i<3;++i) {
        const auto a=triangle[i], b=triangle[(i+1)%3];
        const auto shared=std::find_if(edges.begin(),edges.end(),[&](const auto& edge) {
            return !edge.internal && same(edge.a,b) && same(edge.b,a);
        });
        if (shared==edges.end()) edges.push_back({a,b});
        else shared->internal=true;
    }
    // Every exposed boundary must remain outside the mount. This also catches
    // a window completely enclosed between four supported mount corners.
    const auto interior=glm::max(half-glm::vec2(.001f),glm::vec2(0));
    for (const auto& edge : edges) if (!edge.internal && crossesInterior(edge,interior)) return false;
    return true;
}
}

bool furnitureWallSupport(const CollisionWorld& collision, const CollisionBox& box) {
    const auto bounds=collisionBoxBounds(box,.18f);
    const auto inverse=glm::conjugate(box.rotation);
    std::vector<Wall> walls;
    for (const auto& face : collision.staticFaces(bounds.first,bounds.second)) {
        if (face.terrain || !face.hardSurface) continue;
        std::array<glm::vec3,3> local;
        for (std::size_t i=0;i<3;++i) local[i]=inverse*(face.vertices[i]-box.center);
        const auto normal=glm::cross(local[1]-local[0],local[2]-local[0]);
        if (glm::length(normal)<1e-6f || std::abs(glm::normalize(normal).z)<.999f) continue;
        const float depth=(local[0].z+local[1].z+local[2].z)/3;
        if (depth > -box.halfExtents.z+.005f || depth < -box.halfExtents.z-.16f) continue;
        if (std::max({local[0].z,local[1].z,local[2].z})-std::min({local[0].z,local[1].z,local[2].z})>.005f) continue;
        Triangle triangle{{{local[0].x,local[0].y},{local[1].x,local[1].y},{local[2].x,local[2].y}}};
        if (cross(triangle[1]-triangle[0],triangle[2]-triangle[0])<0) std::swap(triangle[1],triangle[2]);
        auto wall=std::find_if(walls.begin(),walls.end(),[&](const auto& w) { return std::abs(w.depth-depth)<.003f; });
        if (wall==walls.end()) { walls.push_back({depth,{}}); wall=walls.end()-1; }
        if (std::any_of(wall->triangles.begin(),wall->triangles.end(),[&](const auto& existing) {
            return std::all_of(triangle.begin(),triangle.end(),[&](const auto p) {
                return std::any_of(existing.begin(),existing.end(),[&](const auto q) { return same(p,q); });
            });
        })) continue;
        wall->triangles.push_back(triangle);
    }
    const glm::vec2 half(box.halfExtents.x,box.halfExtents.y);
    return std::any_of(walls.begin(),walls.end(),[&](const auto& wall) { return covers(wall,half); });
}
}
