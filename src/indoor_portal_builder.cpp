#include "indoor_portal_builder.hpp"
#include "building_geometry.hpp"
#include "house_floorplan.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

namespace viewer {
namespace {
// These budgets bound a synchronous, once-per-resident-building operation.
// A building that exceeds them continues using the whole-wall proof.
constexpr std::size_t maxTriangles=768, maxCells=64, maxComponentEdges=160;
using Triangle=std::array<glm::vec3,3>;
using Interval=std::pair<double,double>;
struct Rect { double x0, y0, x1, y1; };
struct Edge { glm::dvec2 a,b; };
struct Plane { float at; std::vector<Rect> solid; };

bool appendTriangles(const Model& model,std::size_t id,std::vector<Triangle>& triangles) {
    const auto& draw=model.draws[id];
    const auto& mesh=model.primitives[draw.primitive];
    if (draw.horizontalMotionRadius || draw.fence || mesh.material<0) return true;
    const auto& material=model.materials[mesh.material];
    if (!material.doubleSided || material.alphaMode!="OPAQUE") return true;
    const BuildingMeshView geometry(mesh);
    if (triangles.size()+geometry.indexCount()/3>maxTriangles) return false;
    for (std::size_t i=0; i+2<geometry.indexCount(); i+=3) {
        Triangle t;
        for (int j=0; j<3; ++j)
            t[j]=glm::vec3(draw.transform*glm::vec4(geometry.indexedPosition(i+j),1));
        triangles.push_back(t);
    }
    return true;
}
void sortUnique(std::vector<double>& values) {
    std::sort(values.begin(),values.end());
    values.erase(std::unique(values.begin(),values.end()),values.end());
}
int horizontalAxis(int normal) { return normal==0 ? 2 : 0; }
int verticalAxis(int normal) { return normal==1 ? 2 : 1; }

// For an entire horizontal strip, remove every x that a boundary could reach
// under the allowed projection error. The remaining odd-parity intervals
// must hit an opaque triangle, even on a folded sheet.
void solidStrips(const std::vector<Edge>& edges,double guard,std::vector<Rect>& solid) {
    std::vector<double> rows;
    for (const auto& edge:edges) for (const auto p:{edge.a,edge.b}) {
        rows.push_back(p.y-guard-.001);
        rows.push_back(p.y+guard+.001);
    }
    sortUnique(rows);
    std::vector<double> crossings;
    std::vector<Interval> uncertain;
    for (std::size_t i=1; i<rows.size(); ++i) {
        const double low=rows[i-1], high=rows[i], mid=(low+high)*.5;
        crossings.clear();
        uncertain.clear();
        for (auto [a,b]:edges) {
            if (a.y>b.y) std::swap(a,b);
            if (b.y<low-guard || a.y>high+guard) continue;
            if (a.y==b.y) {
                uncertain.emplace_back(std::min(a.x,b.x)-guard,std::max(a.x,b.x)+guard);
                continue;
            }
            const auto xAt=[&](double y){return a.x+(b.x-a.x)*((y-a.y)/(b.y-a.y));};
            if (a.y<=mid && mid<b.y) crossings.push_back(xAt(mid));
            auto left=xAt(std::max(low-guard,a.y)), right=xAt(std::min(high+guard,b.y));
            if (left>right) std::swap(left,right);
            uncertain.emplace_back(left-guard,right+guard);
        }
        std::sort(crossings.begin(),crossings.end());
        std::sort(uncertain.begin(),uncertain.end());
        for (std::size_t j=1; j<crossings.size(); j+=2) {
            auto left=crossings[j-1];
            const auto right=crossings[j];
            for (const auto& interval:uncertain) {
                if (interval.second<=left) continue;
                if (interval.first>=right) break;
                if (left<interval.first) solid.push_back({left,low,interval.first,high});
                left=std::max(left,interval.second);
            }
            if (left<right) solid.push_back({left,low,right,high});
        }
    }
}

// Combine only triangles that share exact 3D edges. A cancelled diagonal
// then stays joined from every view, including on slightly tilted masonry.
std::vector<Rect> planeSolids(const std::vector<const Triangle*>& group,int axis,float at) {
    using Point=std::array<float,3>;
    using Endpoints=std::array<unsigned,2>;
    struct SharedEdge { std::size_t triangle; bool boundary; };
    std::vector<std::size_t> parent(group.size());
    std::iota(parent.begin(),parent.end(),0);
    const auto root=[&](std::size_t n) {
        while (n!=parent[n]) { parent[n]=parent[parent[n]]; n=parent[n]; }
        return n;
    };
    std::map<Point,unsigned> ids;
    std::vector<glm::vec3> points;
    std::map<Endpoints,SharedEdge> edges;
    std::vector<double> deviation(group.size());
    for (std::size_t i=0; i<group.size(); ++i) {
        const auto& t=*group[i];
        for (auto p:t) deviation[i]=std::max(deviation[i],std::abs(double(p[axis])-at));
        if (deviation[i]>=IndoorPortalGrid::planeTolerance) continue;
        std::array<unsigned,3> indices;
        for (int k=0; k<3; ++k) {
            const auto p=t[k];
            auto entry=ids.emplace(Point{p.x,p.y,p.z},unsigned(points.size()));
            if (entry.second) points.push_back(p);
            indices[k]=entry.first->second;
        }
        for (int k=0; k<3; ++k) {
            auto a=indices[k], b=indices[(k+1)%3];
            if (a>b) std::swap(a,b);
            auto entry=edges.emplace(Endpoints{a,b},SharedEdge{i,true});
            if (!entry.second) {
                auto& shared=entry.first->second;
                parent[root(i)]=root(shared.triangle);
                shared.boundary=!shared.boundary;
            }
        }
    }
    struct Component { std::vector<Edge> edges; double error=0; };
    std::map<std::size_t,Component> components;
    const auto flatten=[&](glm::vec3 p){return glm::dvec2(p[horizontalAxis(axis)],p[verticalAxis(axis)]);};
    for (const auto& [ends,shared]:edges) if (shared.boundary)
        components[root(shared.triangle)].edges.push_back({flatten(points[ends[0]]),flatten(points[ends[1]])});
    for (std::size_t i=0; i<group.size(); ++i) {
        const auto found=components.find(root(i));
        if (found!=components.end()) found->second.error=std::max(found->second.error,deviation[i]);
    }
    std::vector<Rect> result;
    for (const auto& entry:components) {
        const auto& patch=entry.second;
        if (patch.edges.size()<=maxComponentEdges)
            solidStrips(patch.edges,patch.error/IndoorPortalGrid::minimumCosine+.007,result);
    }
    return result;
}

std::vector<Plane> planes(const std::vector<Triangle>& triangles,int axis) {
    std::vector<std::pair<float,const Triangle*>> flat;
    float minimum=std::numeric_limits<float>::max(), maximum=-minimum;
    const int x=horizontalAxis(axis), y=verticalAxis(axis);
    for (const auto& t:triangles) {
        const float low=std::min({t[0][axis],t[1][axis],t[2][axis]});
        const float high=std::max({t[0][axis],t[1][axis],t[2][axis]});
        minimum=std::min(minimum,low);
        maximum=std::max(maximum,high);
        const auto a=t[1]-t[0],b=t[2]-t[0];
        if (high-low<IndoorPortalGrid::planeTolerance && std::abs(a[x]*b[y]-a[y]*b[x])>1.e-7)
            flat.emplace_back((t[0][axis]+t[1][axis]+t[2][axis])/3,&t);
    }
    std::sort(flat.begin(),flat.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    std::vector<Plane> result;
    for (std::size_t i=0; i<flat.size();) {
        const auto level=flat[i].first;
        std::vector<const Triangle*> group;
        do { group.push_back(flat[i++].second); } while (i<flat.size() && flat[i].first-level<=IndoorPortalGrid::planeTolerance);
        auto solid=planeSolids(group,axis,level);
        if (!solid.empty()) result.push_back({level,std::move(solid)});
    }
    if (result.empty() || result.front().at>minimum+.08f) result.insert(result.begin(),{minimum-.01f,{}});
    if (result.back().at<maximum-.08f) result.push_back({maximum+.01f,{}});
    return result;
}

// Complement the union of certified rectangles in one cell interface. Merge
// adjacent strips with the same opening to keep frame-time projection cheap.
std::vector<Rect> openingsIn(const Rect& face,const std::vector<Rect>& solids) {
    std::vector<Rect> clipped;
    std::vector<double> rows{face.y0,face.y1};
    for (const auto& s:solids) {
        Rect r{std::max(face.x0,s.x0),std::max(face.y0,s.y0),std::min(face.x1,s.x1),std::min(face.y1,s.y1)};
        if (r.x0>=r.x1 || r.y0>=r.y1) continue;
        rows.push_back(r.y0); rows.push_back(r.y1);
        clipped.push_back(r);
    }
    sortUnique(rows);
    std::vector<Rect> result;
    std::map<Interval,std::size_t> previous, current;
    std::vector<Interval> covered;
    for (std::size_t i=1; i<rows.size(); ++i) {
        const auto low=rows[i-1],high=rows[i];
        covered.clear(); current.clear();
        for (const auto& r:clipped) if (r.y0<=low && r.y1>=high) covered.emplace_back(r.x0,r.x1);
        std::sort(covered.begin(),covered.end());
        const auto append=[&](double a,double b) {
            if (a>=b) return;
            const Interval span{a,b};
            auto last=previous.find(span);
            if (last==previous.end()) {
                current.emplace(span,result.size());
                result.push_back({a,low,b,high});
            } else {
                current.emplace(span,last->second);
                result[last->second].y1=high;
            }
        };
        auto left=face.x0;
        for (auto [a,b]:covered) {
            append(left,a);
            left=std::max(left,b);
        }
        append(left,face.x1);
        previous.swap(current);
    }
    return result;
}
} // namespace

bool looksThroughInteriorDoor(const HouseFloorplan& plan,glm::vec3 eye,const glm::mat4& view) {
    if (plan.rooms.size()<2 || plan.doors.size()>32) return false;
    const glm::vec3 forward{-view[0][2],-view[1][2],-view[2][2]};
    for (const auto& door:plan.doors) {
        if (door.entrance) continue;
        const auto& p=door.panel;
        const float cosine=glm::dot(forward,p.outward);
        if (std::abs(cosine)<.1f) continue;
        const float distance=glm::dot(p.center-eye,p.outward)/cosine;
        if (distance<=0 || distance>16.f) continue;
        const auto hit=eye+distance*forward-p.center;
        const glm::vec3 right{p.outward.z,0,-p.outward.x};
        if (std::abs(hit.y)<=p.halfExtents.y && std::abs(glm::dot(hit,right))<=p.halfExtents.x) return true;
    }
    return false;
}

std::optional<BuildingPortals> buildIndoorPortals(const HouseFloorplan& plan,const Model& scene,
                                                  const ModelVisibility& visibility) {
    if (plan.footprint.size()<3) return {};
    glm::vec2 longest(0);
    for (std::size_t i=0; i<plan.footprint.size(); ++i) {
        const auto edge=plan.footprint[(i+1)%plan.footprint.size()]-plan.footprint[i];
        if (glm::dot(edge,edge)>glm::dot(longest,longest)) longest=edge;
    }
    if (glm::dot(longest,longest)<1.e-4f) return {};
    const glm::vec3 along=glm::normalize(glm::vec3(longest.x,0,longest.y)),across{-along.z,0,along.x};
    const glm::vec3 origin{plan.footprint[0].x,0,plan.footprint[0].y};
    std::vector<std::size_t> nearby,walls;
    std::vector<Triangle> triangles;
    const auto name=plan.name+"_detailed_walls";
    visibility.query({plan.minimum-glm::vec3(1),plan.maximum+glm::vec3(1)},nearby);
    for (auto id:nearby) {
        const auto& draw=scene.draws[id];
        if (draw.lowDetail || draw.name!=name) continue;
        const auto previous=triangles.size();
        if (!appendTriangles(scene,id,triangles)) return {};
        if (triangles.size()>previous) walls.push_back(id);
    }
    if (walls.empty()) return {};
    for (std::size_t i=0; i<plan.structure.draws.size(); ++i)
        if (!appendTriangles(plan.structure,i,triangles)) return {};
    for (auto& t:triangles) for (auto& p:t) {
        const auto d=p-origin;
        p={glm::dot(d,along),d.y,glm::dot(d,across)};
    }
    std::array<std::vector<Plane>,3> sheets;
    IndoorPortalGrid::Cuts cuts;
    glm::ivec3 dims(0);
    std::size_t cells=1;
    for (int axis=0; axis<3; ++axis) {
        sheets[axis]=planes(triangles,axis);
        dims[axis]=int(sheets[axis].size())-1;
        if (dims[axis]<1) return {};
        cells*=dims[axis];
        if (cells>maxCells) return {};
        for (const auto& sheet:sheets[axis]) cuts[axis].push_back(sheet.at);
    }
    IndoorPortalGrid grid(origin,along,cuts);
    for (int axis=0; axis<3; ++axis) {
        const int a=horizontalAxis(axis),b=verticalAxis(axis);
        glm::ivec3 cell(0);
        for (int level=0; level<=dims[axis]; ++level) {
            const auto& sheet=sheets[axis][level];
            if (sheet.solid.empty()) continue;
            cell[axis]=std::min(level,dims[axis]-1);
            const int side=axis*2+(level==dims[axis]);
            for (cell[a]=0; cell[a]<dims[a]; ++cell[a]) for (cell[b]=0; cell[b]<dims[b]; ++cell[b]) {
                const Rect face{cuts[a][cell[a]],cuts[b][cell[b]],cuts[a][cell[a]+1],cuts[b][cell[b]+1]};
                const auto vertex=[&](double x,double y) {
                    glm::vec3 p;
                    p[axis]=sheet.at; p[a]=float(x); p[b]=float(y);
                    return grid.world(p);
                };
                std::vector<IndoorPortalGrid::Aperture> apertures;
                for (const auto& r:openingsIn(face,sheet.solid))
                    apertures.push_back({vertex(r.x0,r.y0),vertex(r.x1,r.y0),vertex(r.x1,r.y1),vertex(r.x0,r.y1)});
                grid.setOpenings(grid.index(cell),side,std::move(apertures));
            }
        }
    }
    return BuildingPortals{std::move(grid),std::move(walls)};
}

bool BuildingPortals::wallsAreLive(const Model& scene,const ModelVisibility& visibility,glm::vec3 eye,
                                   const glm::mat4& projection,float cacheDistance) const {
    for (auto id:detailedWalls) {
        const auto& draw=scene.draws[id];
        if (draw.detailDistance>0 && !buildingDetailsNear(visibility.detailBounds(id),draw.detailDistance,eye,projection)) return false;
        if (cacheDistance>0) {
            const auto& bounds=visibility.drawBounds(id);
            const auto far=glm::max(glm::abs(bounds.minimum-eye),glm::abs(bounds.maximum-eye));
            if (glm::length(far)+21.f>=cacheDistance) return false;
        }
    }
    return true;
}
} // namespace viewer
