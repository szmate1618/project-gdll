#include "paint_geometry.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
// Intersect a triangle with the four sides of a brush rectangle. Work in
// metres relative to the hit to preserve small strokes far from map origin.
struct Polygon {
    std::array<glm::vec3,8> points{};
    int count=0;
    void clip(glm::vec3 axis,float limit) {
        if (!count) return;
        Polygon result;
        auto a=points[count-1];
        float da=glm::dot(a,axis)-limit;
        for (int i=0;i<count;++i) {
            const auto b=points[i];
            const float db=glm::dot(b,axis)-limit;
            if ((da<0 && db>0) || (da>0 && db<0))
                result.points[result.count++]=a+(b-a)*(da/(da-db));
            if (db<=0) result.points[result.count++]=b;
            a=b; da=db;
        }
        *this=result;
    }
};

void appendMark(const CollisionWorld& world,const PaintStroke& s,bool bullet,
                std::size_t index,std::vector<PaintVertex>& output) {
    const auto normal=s.normal;
    const auto axis=std::abs(normal.y)<.95f ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
    const auto along=s.to-s.from-normal*glm::dot(s.to-s.from,normal);
    const float length=glm::length(along);
    const auto u=length>.0001f ? along/length : glm::normalize(glm::cross(axis,normal));
    const auto v=glm::cross(normal,u);
    const auto raw=bullet ? glm::vec3(1) : sprayColors.at(s.color).rgb;
    const glm::vec4 tint(raw*raw,s.opacity); // Basic material shader consumes linear RGB.
    const auto vertex=[&](glm::vec3 local) {
        const glm::vec4 brush(glm::dot(local,u)/s.radius,glm::dot(local,v)/s.radius,
                              bullet ? -1.f : length/s.radius,float(index%4093));
        return PaintVertex{s.from+local+.003f*normal,normal,brush,tint};
    };
    const auto emit=[&](const CollisionFace& face) {
        Polygon poly;
        for (auto point:face) poly.points[poly.count++]=point-s.from;
        poly.clip(-u,s.radius); poly.clip(u,length+s.radius);
        poly.clip(v,s.radius); poly.clip(-v,s.radius);
        for (int i=2;i<poly.count;++i) {
            const auto a=poly.points[0], b=poly.points[i-1], c=poly.points[i];
            const float winding=glm::dot(glm::cross(b-a,c-a),normal);
            if (std::abs(winding)<1e-10f) continue;
            output.push_back(vertex(a));
            output.push_back(vertex(winding>0 ? b : c));
            output.push_back(vertex(winding>0 ? c : b));
        }
    };
    const auto lo=glm::min(s.from,s.to)-glm::vec3(s.radius+.008f);
    const auto hi=glm::max(s.from,s.to)+glm::vec3(s.radius+.008f);
    for (const auto& face:world.staticFaces(lo,hi)) {
        if (bullet ? !face.building : !face.paintable) continue;
        const auto& p=face.vertices;
        const auto n=glm::normalize(glm::cross(p[1]-p[0],p[2]-p[0]));
        if (std::abs(glm::dot(n,normal))<.995f || std::abs(glm::dot(n,s.to-p[0]))>.006f) continue;
        if (face.windowWall==SIZE_MAX) { emit(p); continue; }
        // Exclude the whole aperture regardless of current pane state. Marks
        // beside an intact window stay on the masonry when it later opens.
        std::vector<DoorOpening> openings;
        const auto& windows=*world.windows();
        for (auto id:windows.nearbyOpenings(lo,hi)) {
            const auto& w=windows.opening(id);
            if (windows.building(id).wall!=face.windowWall) continue;
            openings.push_back({w.center-w.right()*(w.width*.5f),w.right(),w.outward(),w.width,
                                w.center.y-w.height*.5f,w.center.y+w.height*.5f});
        }
        for (const auto& piece:cutCollisionDoorways(p,openings)) emit(piece);
    }
}
} // namespace

void appendPaintGeometry(const CollisionWorld& world,const PaintStroke& stroke,
                         std::size_t index,std::vector<PaintVertex>& output) {
    appendMark(world,stroke,false,index,output);
}
void appendBulletGeometry(const CollisionWorld& world,const BuildingHit& hit,
                          std::uint32_t seed,std::vector<PaintVertex>& output) {
    appendMark(world,{hit.point,hit.point,hit.normal,.02f,1,0},true,seed,output);
}
} // namespace viewer
