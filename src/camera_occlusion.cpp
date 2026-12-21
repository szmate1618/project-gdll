#include "camera_occlusion.hpp"
#include "building_geometry.hpp"
#include "floorplan_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string_view>

namespace viewer {
namespace {
constexpr auto interiorSource = std::numeric_limits<std::size_t>::max();
constexpr float indoorDepth = 16.f, outdoorDepth = 100.f, rebuildDistance = 4.f;
constexpr std::size_t maxOutdoorSources = 24;

std::string_view owner(std::string_view name) {
    if (name.substr(0, 9) != "building_") return {};
    for (std::string_view suffix : {"_detailed_walls", "_walls", "_roof"}) {
        if (name.size() > suffix.size() && name.substr(name.size() - suffix.size()) == suffix)
            return name.substr(0, name.size() - suffix.size());
    }
    return {};
}
using Tri = std::array<glm::vec3,3>;
bool merge(const Tri& a, const Tri& b, std::array<glm::vec3,4>& q) {
    for (int i=0;i<3;++i) for (int j=0;j<3;++j) {
        if (a[i]!=b[(j+1)%3] || a[(i+1)%3]!=b[j]) continue;
        q={a[(i+1)%3], a[(i+2)%3], a[i], b[(j+2)%3]};
        const auto n=glm::cross(q[1]-q[0],q[2]-q[0]);
        const auto length=glm::length(n);
        if (length<.001f || std::abs(glm::dot(n,q[3]-q[0]))>.0001f*length) return false;
        for (int k=0;k<4;++k)
            if (glm::dot(n,glm::cross(q[(k+1)%4]-q[k],q[(k+2)%4]-q[(k+1)%4]))<=0) return false;
        return true;
    }
    return false;
}
}

void CameraOcclusion::append(const Model& model, std::size_t id, std::size_t source, const VisibilityBounds& region) {
    const auto& draw=model.draws[id];
    const auto& mesh=model.primitives[draw.primitive];
    const auto* mat=mesh.material>=0 ? &model.materials.at(mesh.material) : nullptr;
    if ((mat && mat->alphaMode!="OPAQUE") || draw.horizontalMotionRadius!=0 || draw.fence) return;
    const auto determinant=glm::determinant(glm::mat3(draw.transform));
    if (!std::isfinite(determinant) || determinant==0) return;
    const auto max=std::numeric_limits<float>::max();
    Surface surface{source,mat && mat->doubleSided,{glm::vec3(max),glm::vec3(-max)},{},{}};
    const BuildingMeshView geometry(mesh);
    const auto triangle=[&](std::size_t first) {
        Tri t;
        for(int i=0;i<3;++i) t[i]=glm::vec3(draw.transform*glm::vec4(geometry.indexedPosition(first+i),1));
        // Map draws switch OpenGL winding on reflection. Streamed floorplan
        // draws use the world-space winding directly.
        if (source != interiorSource && determinant < 0) std::swap(t[1],t[2]);
        return t;
    };
    for (std::size_t i=0;i+2<geometry.indexCount();i+=3) {
        const auto t=triangle(i);
        Face f{{t[0],t[1],t[2],t[2]},3};
        if (i+5<geometry.indexCount() && merge(t,triangle(i+3),f.points)) { f.count=4; i+=3; }
        else f.points={t[0],t[1],t[2],t[2]};
        auto lo=f.points[0],hi=lo;
        for (int j=1;j<f.count;++j) { lo=glm::min(lo,f.points[j]); hi=glm::max(hi,f.points[j]); }
        if (glm::all(glm::lessThanEqual(lo,region.maximum)) && glm::all(glm::greaterThanEqual(hi,region.minimum))) {
            surface.faces.push_back(f);
            surface.bounds.minimum=glm::min(surface.bounds.minimum,lo);
            surface.bounds.maximum=glm::max(surface.bounds.maximum,hi);
        }
    }
    if (mode_ != CameraOcclusionMode::General && surface.doubleSided) collectPanels(surface);
    if (!surface.faces.empty()) surfaces_.push_back(std::move(surface));
}

void CameraOcclusion::collectPanels(Surface& surface) const {
    // Similar planes are likely to stay in front of the camera together.
    // Only identical endpoints cancel an edge, and all faces are two-sided.
    using Key=std::array<int,4>;
    std::map<Key,std::vector<const Face*>> groups;
    for (const auto& f:surface.faces) {
        auto n=glm::cross(f.points[1]-f.points[0],f.points[2]-f.points[0]);
        const auto length=glm::length(n); if (length<.001f) continue;
        n/=length;
        const auto d=glm::dot(n,f.points[0]-anchor_);
        groups[{int(std::round(n.x*128)),int(std::round(n.y*128)),int(std::round(n.z*128)),int(std::round(d*16))}].push_back(&f);
    }
    for (const auto& entry:groups) {
        if(entry.second.size()<2) continue;
        OcclusionSurface panel;
        std::map<std::array<float,3>,std::size_t> points;
        std::set<std::array<std::size_t,2>> edges;
        for(const auto* face:entry.second) {
            std::array<std::size_t,4> indices;
            for(int i=0;i<face->count;++i) {
                const auto p=face->points[i];
                const auto found=points.emplace(std::array<float,3>{p.x,p.y,p.z},panel.points.size());
                if(found.second) panel.points.push_back(p);
                indices[i]=found.first->second;
            }
            for(int i=0;i<face->count;++i) {
                auto a=indices[i],b=indices[(i+1)%face->count]; if(a>b) std::swap(a,b);
                const std::array<std::size_t,2> edge{a,b};
                auto found=edges.insert(edge); if(!found.second) edges.erase(found.first);
            }
        }
        if(edges.empty()) continue;
        panel.boundary.assign(edges.begin(),edges.end());
        surface.panels.push_back(std::move(panel));
    }
}

const std::optional<OcclusionView>& CameraOcclusion::evaluate(const ModelVisibility& visibility,
        const FloorplanLayer* floors, glm::vec3 eye, const glm::mat4& view, const glm::mat4& projection,
        int width, int height, float cacheDistance) {
    const bool indoor = mode_ != CameraOcclusionMode::General;
    const HouseFloorplan* plan = nullptr;
    if (indoor && floors) {
        for (const auto& entry : floors->resident()) {
            if (entry.second.containsInterior(eye)) {
                plan = &entry.second;
                break;
            }
        }
    }
    if (indoor && !plan) {
        if (prepared_) {
            portals_.reset();
            portalBuildAttempted_=false;
            prepared_=false;
        }
        result_.reset();
        return result_;
    }
    const auto revision = indoor ? floors->revision() : 0;
    const bool rebuild = !prepared_ || glm::distance(eye, anchor_) > rebuildDistance ||
        floors_ != floors || revision_ != revision || (plan && plan->name != building_);
    if (!rebuild && previousEye_ == eye && previousView_ == view && previousProjection_ == projection &&
        size_ == glm::ivec2(width, height) && cacheDistance_ == cacheDistance) return result_;
    const float limit = indoor ? indoorDepth : outdoorDepth;
    if (rebuild) {
        if (floors_!=floors || revision_!=revision || (plan && building_!=plan->name)) {
            portals_.reset();
            portalBuildAttempted_=false;
        }
        prepared_ = true;
        anchor_ = eye;
        floors_ = floors;
        revision_ = revision;
        building_ = plan ? plan->name : std::string{};
        surfaces_.clear();
        const float radius = limit*2 + rebuildDistance;
        const VisibilityBounds region{eye-glm::vec3(radius),eye+glm::vec3(radius)};
        visibility.query(region,candidates_);
        if (!indoor) {
            candidates_.erase(std::remove_if(candidates_.begin(),candidates_.end(),[&](auto id) {
                return owner(scene_.draws[id].name).empty();
            }),candidates_.end());
            // The ranking selects nearby blocker candidates. Visibility is
            // decided separately using their actual projected geometry.
            const auto score=[&](std::size_t id) {
                const auto& b=visibility.drawBounds(id);
                const auto size=b.maximum-b.minimum, distance=eye-glm::clamp(eye,b.minimum,b.maximum);
                return glm::dot(size,size)/(1.f+glm::dot(distance,distance));
            };
            if (candidates_.size() > maxOutdoorSources) {
                std::partial_sort(candidates_.begin(), candidates_.begin()+maxOutdoorSources, candidates_.end(), [&](auto a, auto b) {
                    const auto sa = score(a), sb = score(b);
                    return sa != sb ? sa > sb : a < b;
                });
                candidates_.resize(maxOutdoorSources);
            }
        }
        for (auto id:candidates_) {
            const auto name=owner(scene_.draws[id].name);
            if (!name.empty() && (!plan || name==plan->name)) append(scene_,id,id,region);
        }
        if (plan) {
            const auto& structure=floors->renderModel();
            for (std::size_t i=0;i<structure.draws.size();++i)
                if (!floors->doorDraws().count(i)) append(structure,i,interiorSource,region);
        }
    }
    previousEye_ = eye;
    previousView_ = view;
    previousProjection_ = projection;
    size_ = {width, height};
    cacheDistance_ = cacheDistance;
    const bool portalsEnabled = mode_ == CameraOcclusionMode::IndoorPortals;
    const bool fullViewOnly = portalsEnabled || mode_ == CameraOcclusionMode::IndoorFullView;
    OcclusionTiles tiles(projection, width, height, limit, fullViewOnly);
    const Frustum frustum(projection*view);
    for (const auto& surface:surfaces_) {
        if (!frustum.intersects(surface.bounds.minimum,surface.bounds.maximum)) continue;
        if (surface.source!=interiorSource) {
            const auto id=surface.source;
            const auto& draw=scene_.draws[id];
            if (draw.detailDistance>0 && draw.lowDetail==buildingDetailsNear(visibility.detailBounds(id),draw.detailDistance,eye,projection)) continue;
            // A stale far-cache image cannot certify a live occluder. The
            // capture origin may be up to 20 m from the current camera.
            if (cacheDistance>0) {
                const auto farthest = glm::max(glm::abs(surface.bounds.minimum-eye),
                                               glm::abs(surface.bounds.maximum-eye));
                if (glm::length(farthest)+21.f >= cacheDistance) continue;
            }
        }
        for (const auto& face : surface.faces) {
            tiles.add(face.points.data(), face.count, surface.doubleSided, view);
            if (fullViewOnly && tiles.fullViewCovered()) break;
        }
        if (fullViewOnly && tiles.fullViewCovered()) break;
        for (const auto& panel : surface.panels) {
            tiles.add(panel, view);
            if (fullViewOnly && tiles.fullViewCovered()) break;
        }
        if (fullViewOnly && tiles.fullViewCovered()) break;
    }
    result_=tiles.result(projection,view);
    if (!result_ && portalsEnabled && (!portalBuildAttempted_ || portals_) &&
        looksThroughInteriorDoor(*plan,eye,view) && floors->isRendered(plan->name)) {
        if (!portalBuildAttempted_) {
            portals_=buildIndoorPortals(*plan,scene_,visibility);
            portalBuildAttempted_=true;
        }
        if (portals_ && portals_->wallsAreLive(scene_,visibility,eye,projection,cacheDistance))
            result_=portals_->grid.evaluate(eye,view,projection,width,height);
    }
    return result_;
}
} // namespace viewer
