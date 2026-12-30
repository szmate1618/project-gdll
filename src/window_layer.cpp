#include "window_layer.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace viewer {
namespace {
constexpr float cellSize = 12;
int cell(float x) { return static_cast<int>(std::floor(x/cellSize)); }
std::int64_t key(int x,int z) { return std::int64_t(x)*4294967296LL + std::uint32_t(z); }
std::int64_t key(glm::vec3 p) { return key(cell(p.x),cell(p.z)); }
bool ends(const std::string& name, std::string_view suffix) {
    return name.size()>suffix.size() && name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0;
}
using GroupKey = std::pair<std::string,std::array<float,16>>;
GroupKey group(const DrawInstance& draw) {
    GroupKey result{draw.detailGroup,{}};
    for (int i=0;i<16;++i) result.second[i]=draw.transform[i/4][i%4];
    return result;
}

// Connected components, independent of vertex and triangle ordering within
// the indexed quad. Reject ambiguous legacy overlays as a complete draw.
bool extract(const Primitive& mesh,const glm::mat4& world,std::uint32_t building,
             std::vector<WindowOpening>& openings) {
    std::vector<unsigned> parent(mesh.vertices.size());
    std::iota(parent.begin(),parent.end(),0u);
    const auto root=[&](unsigned i) {
        while (parent[i]!=i) { parent[i]=parent[parent[i]]; i=parent[i]; }
        return i;
    };
    for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        if (std::max({mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]})>=parent.size()) return false;
        const auto a=root(mesh.indices[i]);
        parent[root(mesh.indices[i+1])]=a;
        parent[root(mesh.indices[i+2])]=a;
    }
    struct Quad { glm::vec3 low{1e9f}, high{-1e9f}; unsigned count=0; };
    std::vector<Quad> bounds(parent.size());
    for (unsigned i=0;i<parent.size();++i) {
        auto& q=bounds[root(i)];
        const auto p=glm::vec3(world*glm::vec4(mesh.vertices[i].position,1));
        q.low=glm::min(q.low,p); q.high=glm::max(q.high,p); ++q.count;
    }
    const auto normal=glm::transpose(glm::inverse(glm::mat3(world)));
    for (unsigned i=0;i<bounds.size();++i) {
        const auto& q=bounds[i];
        if (!q.count) continue;
        const auto n=glm::normalize(normal*mesh.vertices[i].normal);
        const auto size=q.high-q.low;
        const float width=glm::length(glm::vec2(size.x,size.z));
        if (q.count!=4 || !(std::abs(n.y)<.001f && width>.25f && size.y>.25f)) return false;
        openings.push_back({(q.low+q.high)*.5f,{n.x,n.z},width,size.y,building});
    }
    return true;
}
} // namespace

WindowLayer::WindowLayer(Model& model) {
    struct Pair { std::size_t wall=SIZE_MAX, detail=SIZE_MAX; };
    std::map<GroupKey,Pair> groups;
    std::vector<std::size_t> draws;
    std::size_t expected=0;
    for (std::size_t i=0;i<model.draws.size();++i) {
        const auto& d=model.draws[i];
        if (d.detailGroup.empty() || !d.detailDistance || d.name.rfind("building_",0)!=0) continue;
        if (d.lowDetail && ends(d.name,"_walls")) groups[group(d)].wall=i;
        else if (!d.lowDetail && ends(d.name,"_detailed_walls")) groups[group(d)].detail=i;
        else if (!d.lowDetail && ends(d.name,"_windows")) {
            draws.push_back(i); expected+=model.primitives.at(d.primitive).indices.size()/6;
        }
    }
    if (draws.empty()) return;
    byDraw_.resize(model.draws.size(),UINT32_MAX);
    openings_.reserve(expected);
    for (const auto i:draws) {
        auto& d=model.draws[i];
        const auto pair=groups[group(d)];
        if (pair.wall==SIZE_MAX || pair.detail==SIZE_MAX) continue;
        const auto name=d.name.substr(0,d.name.size()-8);
        const auto first=static_cast<std::uint32_t>(openings_.size());
        const auto index=static_cast<std::uint32_t>(buildings_.size());
        // A split export can use multiple glass draws for one wall. Keep
        // their draw ranges separate but share edits and collision cutouts.
        const auto owner=byDraw_[pair.wall]==UINT32_MAX?index:byDraw_[pair.wall];
        if (!extract(model.primitives.at(d.primitive),d.transform,owner,openings_) || first==openings_.size()) {
            openings_.resize(first); continue;
        }
        const bool paired=doubleWindows(name);
        for (auto k=first;k<openings_.size();++k) {
            const auto& w=openings_[k];
            cells_[key(w.center)].push_back(2*k);
            d.horizontalMotionRadius=std::max(d.horizontalMotionRadius,w.width*(paired?.5f:1.f));
            padding_=std::max(padding_,std::max(w.width*1.6f,w.height*.5f)+.1f);
        }
        byDraw_[i]=index;
        byDraw_[pair.wall]=owner;
        buildings_.push_back({name,pair.wall,i,{},d.detailDistance,paired,first,
                              static_cast<std::uint32_t>(openings_.size()),0,{}});
    }
    // Same transformed group bounds, including moving panels, as the renderer.
    const ModelVisibility visibility(model);
    for (auto& b:buildings_) b.bounds=visibility.detailBounds(b.draw);
}

const WindowBuilding* WindowLayer::forDraw(std::size_t draw) const {
    return draw<byDraw_.size() && byDraw_[draw]!=UINT32_MAX ? &buildings_[byDraw_[draw]] : nullptr;
}
bool WindowLayer::present(std::uint32_t id) const {
    return id/2<openings_.size() && (!(id&1) || building(id).paired);
}
WindowState WindowLayer::state(std::uint32_t id) const {
    const auto it=modified_.find(id);
    return it==modified_.end() ? WindowState{id} : it->second.state;
}
WindowLeaf WindowLayer::leaf(std::uint32_t id,std::uint16_t angle) const {
    const auto& w=opening(id);
    const bool paired=building(id).paired;
    const float sign=(id&1)?-1.f:1.f;
    const auto half=w.halfAperture();
    const float width=paired ? half.x : 2*half.x;
    const auto hinge=w.center-sign*half.x*w.right();
    const float a=glm::radians(.01f*angle);
    // Both free edges swing into the room from opposite jambs.
    const auto right=std::cos(a)*w.right()-sign*std::sin(a)*w.outward();
    // The two meeting stiles each carry half of the center strip. Keep the
    // glass in its painted bounds by widening only the free edge of each leaf.
    const float extra=paired ? .35f*w.border() : 0.f;
    return {hinge+sign*.5f*width*right,right,glm::cross(right,glm::vec3(0,1,0)),
            width,2*half.y,1.2f*w.border(),-sign*.5f*extra};
}
std::array<WindowRail,4> WindowLeaf::rails() const {
    const auto glass=halfGlass();
    const float x=.5f*width, y=.5f*height;
    const float left=glassOffset-glass.x, rightEdge=glassOffset+glass.x;
    return {{{-x,left,-y,y},{rightEdge,x,-y,y},
             {left,rightEdge,-y,-glass.y},{left,rightEdge,glass.y,y}}};
}
bool WindowLayer::detailed(const WindowBuilding& b,WindowView view) const {
    glm::mat4 projection(1);
    projection[1][1]=view.projectionY;
    return buildingDetailsNear(b.bounds,b.distance,view.eye,projection);
}
void WindowLayer::setObservers(std::vector<WindowView> observers) {
    views_=std::move(observers);
    for (auto it=cuts_.begin();it!=cuts_.end();) {
        if (!active(*forDraw(it->first))) it=cuts_.erase(it);
        else ++it;
    }
}
bool WindowLayer::active(const WindowBuilding& b) const {
    return std::any_of(views_.begin(),views_.end(),[&](WindowView v){return detailed(b,v);});
}
float WindowLayer::projectionAt(glm::vec3 eye) const {
    if (hasCutouts()) for (const auto& view:views_) {
        const auto delta=eye-view.eye;
        if (glm::dot(delta,delta)<.01f) return view.projectionY;
    }
    return 1.7320508f;
}
void WindowLayer::setAngle(std::uint32_t id,float degrees) {
    if (!std::isfinite(degrees)) throw std::invalid_argument("Invalid sash angle");
    auto next=state(id);
    next.angle=std::uint16_t(std::lround(100*std::clamp(degrees,0.f,90.f)));
    apply(next);
}
void WindowLayer::apply(WindowState next) {
    if (!present(next.id) || !next.valid()) throw std::invalid_argument("Invalid window state");
    const auto previous=state(next.id);
    if (previous.angle==next.angle && previous.breakAngle==next.breakAngle && previous.u==next.u &&
        previous.v==next.v && previous.outward==next.outward && previous.breakTick==next.breakTick) return;
    const auto& w=opening(next.id);
    auto& b=buildings_[w.building];
    auto& change=modified_[next.id];
    if (change.revision) changes_.erase(change.revision);
    b.revision=++revision_;
    // Keep a close record for peers that saw the open sash. Locally an
    // intact closed sash can return to the original wall and glass batch.
    const bool wasCut=previous.cutsWall();
    const bool cut=next.cutsWall();
    const auto erase=[&](auto& ids) { ids.erase(std::find(ids.begin(),ids.end(),next.id)); };
    const auto updateCell=[&](Cells& grid,bool add) {
        const auto keyId=key(w.center);
        auto& ids=grid[keyId];
        if (add) ids.push_back(next.id);
        else {
            erase(ids);
            if (ids.empty()) grid.erase(keyId);
        }
    };
    if (bool(previous.angle)!=bool(next.angle)) updateCell(swungCells_,next.angle!=0);
    if (wasCut!=cut) {
        b.cutRevision=revision_;
        cuts_.erase(b.wall);
        updateCell(changedCells_,cut);
        if (cut) {
            b.modified.push_back(next.id);
            ++cutHeights_[w.height];
        } else {
            erase(b.modified);
            const auto it=cutHeights_.find(w.height);
            if (!--it->second) cutHeights_.erase(it);
        }
    }
    changes_.emplace(revision_,next.id);
    change={next,revision_};
}
void WindowLayer::reset() {
    cuts_.clear();
    breaks_.clear();
    for (const auto& entry:modified_) {
        auto& b=buildings_[opening(entry.first).building];
        b.modified.clear(); b.revision=b.cutRevision=0;
    }
    changes_.clear(); modified_.clear(); changedCells_.clear(); swungCells_.clear(); cutHeights_.clear(); ++revision_;
}
std::vector<std::uint32_t> WindowLayer::query(glm::vec3 low,glm::vec3 high,const Cells& grid) const {
    if (grid.empty()) return {};
    std::vector<std::uint32_t> ids;
    const auto a=glm::clamp(low-padding_,glm::vec3(-1e8f),glm::vec3(1e8f));
    const auto b=glm::clamp(high+padding_,glm::vec3(-1e8f),glm::vec3(1e8f));
    const int left=cell(a.x), right=cell(b.x), first=cell(a.z), last=cell(b.z);
    const auto append=[&](const auto& candidates) {
        for (const auto id:candidates) {
            const auto& p=opening(id).center;
            if (glm::all(glm::greaterThanEqual(p,a)) && glm::all(glm::lessThanEqual(p,b))) ids.push_back(id);
        }
    };
    if ((double(right)-left+1)*(last-first+1)>grid.size()) {
        for (const auto& entry:grid) append(entry.second);
    } else for (int x=left;x<=right;++x) for (int z=first;z<=last;++z) {
        const auto it=grid.find(key(x,z));
        if (it!=grid.end()) append(it->second);
    }
    return ids;
}
std::vector<std::uint32_t> WindowLayer::nearby(glm::vec3 low,glm::vec3 high) const { return query(low,high,changedCells_); }
std::vector<std::uint32_t> WindowLayer::nearbySwung(glm::vec3 low,glm::vec3 high) const { return query(low,high,swungCells_); }
} // namespace viewer
