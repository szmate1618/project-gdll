#include "scenery_panels.hpp"
#include "building_geometry.hpp"

#include <algorithm>
#include <tuple>

namespace viewer {
namespace {
auto key(const SceneryWall& w) {
    return std::tie(w.a.x,w.a.y,w.b.x,w.b.y,w.bottom,w.top);
}
struct Half { SceneryWall wall; unsigned missing; };
}

std::vector<SceneryWall> sceneryWalls(const Primitive& mesh, const glm::mat4& transform) {
    const BuildingMeshView geometry(mesh);
    std::vector<Half> halves;
    for (std::size_t i=0; i+2<geometry.indexCount(); i+=3) {
        glm::vec2 ends[3];
        float heights[3];
        for (int j=0; j<3; ++j) {
            const auto p = transform * glm::vec4(geometry.indexedPosition(i+j),1);
            ends[j] = {p.x,p.z};
            heights[j] = p.y;
        }
        const auto pair = std::minmax_element(ends,ends+3,[](auto a,auto b) {
            return std::tie(a.x,a.y) < std::tie(b.x,b.y);
        });
        const auto y = std::minmax_element(heights,heights+3);
        SceneryWall wall{*pair.first,*pair.second,*y.first,*y.second};
        if (wall.a==wall.b || wall.bottom==wall.top) continue;
        unsigned bits = 0;
        for (int j=0; j<3; ++j) {
            if ((ends[j]!=wall.a && ends[j]!=wall.b) ||
                (heights[j]!=wall.bottom && heights[j]!=wall.top)) { bits=0; break; }
            bits |= 1u << (unsigned(ends[j]==wall.b)*2 + unsigned(heights[j]==wall.top));
        }
        const unsigned missing = 15u ^ bits;
        if (missing && !(missing & (missing-1))) halves.push_back({wall,missing});
    }
    std::sort(halves.begin(),halves.end(),[](const auto& a, const auto& b) {
        return key(a.wall) < key(b.wall);
    });
    std::vector<SceneryWall> result;
    for (std::size_t i=0; i<halves.size();) {
        const auto& wall=halves[i].wall;
        unsigned missing=0;
        do { missing |= halves[i++].missing; } while (i<halves.size() && key(wall)==key(halves[i].wall));
        // Opposite missing corners imply the same diagonal and both halves.
        if ((missing & 9)==9 || (missing & 6)==6) result.push_back(wall);
    }
    return result;
}

void mergeSceneryWalls(std::vector<SceneryWall>& walls) {
    std::sort(walls.begin(),walls.end(),[](const auto& a,const auto& b) { return key(a)<key(b); });
    std::size_t n=0;
    for (const auto& w:walls) {
        if (n && walls[n-1].a==w.a && walls[n-1].b==w.b && walls[n-1].top==w.bottom)
            walls[n-1].top=w.top;
        else walls[n++]=w;
    }
    walls.resize(n);
    const auto horizontal = [](const auto& w) { return std::tie(w.bottom,w.top,w.a.x,w.a.y); };
    std::sort(walls.begin(),walls.end(),[&](const auto& a,const auto& b) { return horizontal(a)<horizontal(b); });
    n=0;
    for (const auto& w:walls) {
        if (n && walls[n-1].bottom==w.bottom && walls[n-1].top==w.top && walls[n-1].b==w.a) {
            const auto u=glm::dvec2(w.a)-glm::dvec2(walls[n-1].a), v=glm::dvec2(w.b)-glm::dvec2(w.a);
            if (u.x*v.y==u.y*v.x && glm::dot(u,v)>0) {
                walls[n-1].b=w.b;
                continue;
            }
        }
        walls[n++]=w;
    }
    walls.resize(n);
}
} // namespace viewer
