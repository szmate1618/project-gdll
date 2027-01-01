#include "window_layer.hpp"
#include "door_collision.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
bool inside(glm::vec2 p,glm::vec2 half) { return glm::all(glm::lessThanEqual(glm::abs(p),half)); }

std::optional<WindowHit> intersect(const WindowLayer& layer,std::uint32_t id,glm::vec3 origin,
                                   glm::vec3 direction,float reach,bool grab) {
    const auto state=layer.state(id);
    const auto& w=layer.opening(id);
    const auto leaf=layer.leaf(id,state.angle);
    const float dot=glm::dot(direction,leaf.outward);
    if (std::abs(dot)<1e-6f) return {};
    const auto plane=state.angle ? leaf.center : w.center;
    const float distance=glm::dot(plane-origin,leaf.outward)/dot;
    if (distance<0 || distance>reach) return {};
    const auto point=origin+distance*direction;
    auto local=leaf.local(point);
    if (state.angle) {
        if (!inside(local,glm::vec2(leaf.width,leaf.height)*.5f)) return {};
    } else {
        // Use the same origin for both closed leaves so roundoff cannot
        // send a ray between their edges on a diagonal wall.
        const float x=glm::dot(point-w.center,w.right());
        if (!inside({x,point.y-w.center.y},w.halfAperture())) return {};
        if (layer.building(id).paired) {
            if ((id&1) ? x<0 : x>0) return {};
            local.x=x+((id&1) ? -.5f : .5f)*leaf.width;
        }
    }
    if (state.broken() && leaf.brokenGap.contains(local)) return {};
    const bool glass=!state.broken() && inside(leaf.glassLocal(point),leaf.halfGlass());
    // Only the indoor handle can unlatch a fully closed leaf.
    if (grab && !state.angle && glm::dot(origin-w.center,w.outward())>=0) return {};
    return WindowHit{id,point,distance,glass};
}
} // namespace

CollisionBox WindowLeaf::box() const {
    return {center,{width*.5f,height*.5f,.014f},glm::quat_cast(glm::mat3(right,glm::vec3(0,1,0),outward))};
}
std::vector<CollisionBox> WindowLayer::colliders(std::uint32_t id,std::uint16_t angle) const {
    const auto panel=leaf(id,angle);
    const auto box=panel.box();
    if (!state(id).broken()) return {box};
    std::vector<CollisionBox> out;
    out.reserve(4);
    panel.visitBrokenRails([&](float left,float right,float bottom,float top) {
        const auto center=panel.point(.5f*(left+right),.5f*(bottom+top));
        out.push_back({center,{.5f*(right-left),.5f*(top-bottom),box.halfExtents.z},box.rotation});
    });
    return out;
}
WindowLayer::WallCuts& WindowLayer::wallCuts(const WindowBuilding& b) const {
    auto& wall=cuts_[b.wall];
    if (!wall.openings.empty()) return wall;
    wall.openings.reserve(b.modified.size());
    for (const auto id:b.modified) {
        // Cut the pair once. Two independently rounded edges can leave a
        // sliver of wall across the middle, especially on rotated facades.
        const bool both=b.paired && state(id^1u).cutsWall();
        if (both && (id&1)) continue;
        const auto& w=opening(id);
        const auto half=w.halfAperture();
        const auto left=(id&1) ? w.center : w.center-half.x*w.right();
        const float width=b.paired && !both ? half.x : 2*half.x;
        wall.openings.push_back({left,w.right(),w.outward(),width,w.center.y-half.y,w.center.y+half.y});
    }
    return wall;
}
const std::vector<MasonryFace>* WindowLayer::masonry(const StaticCollisionFace& face) const {
    const auto* b=forDraw(face.windowWall);
    if (!b || b->modified.empty() || !active(*b)) return nullptr;
    // The static BVH, melee sweeps and rigid-body cells all use the same
    // original triangle IDs. Clip each triangle lazily once per aperture edit.
    auto& wall=wallCuts(*b);
    auto [it,inserted]=wall.faces.try_emplace(face.index);
    if (inserted) {
        const auto parts=cutCollisionDoorways(face.vertices,wall.openings);
        it->second.reserve(parts.size());
        for (const auto& p:parts)
            it->second.push_back({p,glm::min(p[0],glm::min(p[1],p[2])),glm::max(p[0],glm::max(p[1],p[2]))});
    }
    return &it->second;
}
bool WindowLayer::aperture(std::size_t wall,glm::vec3 point,WindowView view) const {
    const auto* b=forDraw(wall);
    if (!b || b->modified.empty() || !detailed(*b,view)) return false;
    for (const auto& cut:wallCuts(*b).openings) {
        const auto delta=point-cut.hinge;
        const float x=glm::dot(delta,cut.right);
        if (x>0 && x<cut.width && point.y>cut.bottom && point.y<cut.top &&
            std::abs(glm::dot(cut.outward,delta))<.025f) return true;
    }
    return false;
}
std::optional<WindowHit> WindowLayer::pick(glm::vec3 eye,glm::vec3 direction,float reach,bool grab) const {
    const auto end=eye+direction*reach;
    std::optional<WindowHit> result;
    for (auto id:query(glm::min(eye,end),glm::max(eye,end),cells_)) {
        const auto& b=building(id);
        if (!detailed(b,{eye})) continue;
        for (auto side=id;side<=id+unsigned(b.paired);++side) {
            if (const auto hit=intersect(*this,side,eye,direction,reach,grab)) {
                result=hit; reach=hit->distance;
            }
        }
    }
    return result;
}
std::optional<WindowHit> WindowLayer::movedHit(WindowView view,glm::vec3 direction,float reach) const {
    if (!hasCutouts()) return {};
    std::optional<WindowHit> result;
    const auto end=view.eye+direction*reach;
    for (auto id:nearby(glm::min(view.eye,end),glm::max(view.eye,end))) {
        if (!detailed(building(id),view)) continue;
        if (const auto hit=intersect(*this,id,view.eye,direction,reach,false)) {
            result=hit; reach=hit->distance;
        }
    }
    return result;
}
std::optional<WindowHit> WindowLayer::wallHit(std::size_t wall,glm::vec3 p,WindowView view) const {
    const auto* b=forDraw(wall);
    if (!b || !detailed(*b,view)) return {};
    // Adjoining mapped buildings sometimes share a wall plane. At equal
    // depth prefer the pane facing the shooter, independent of BVH ordering.
    std::optional<WindowHit> back,frame;
    for (const auto first:query(p,p,cells_)) {
        const auto& candidate=building(first);
        const bool same=candidate.wall==wall;
        const auto& w=opening(first);
        const bool facing=glm::dot(w.outward(),view.eye-p)>0;
        if (!same && (!facing || !detailed(candidate,view))) continue;
        if (std::abs(glm::dot(w.outward(),p-w.center))>(same?.025f:.0005f)) continue;
        // The collision wall also spans the fixed frame and closed stiles.
        // They block a pellet but cannot support a masonry mark.
        if (same && inside({glm::dot(w.right(),p-w.center),p.y-w.center.y},glm::vec2(w.width,w.height)*.5f))
            frame=WindowHit{first,p,glm::length(p-view.eye),false};
        for (auto id=first;id<=first+unsigned(candidate.paired);++id) {
            const auto s=state(id);
            if (s.cutsWall()) continue;
            const auto panel=leaf(id,0);
            if (!inside(panel.glassLocal(p),panel.halfGlass())) continue;
            WindowHit hit{id,p,glm::length(p-view.eye),true};
            if (facing) return hit;
            back=hit;
        }
    }
    return back ? back : frame;
}
bool WindowLayer::shatter(const WindowHit& hit,glm::vec3 direction,std::uint32_t tick) {
    if (!hit.glass || !present(hit.id)) return false;
    auto s=state(hit.id);
    if (s.broken()) return false;
    const auto panel=leaf(hit.id,s.angle);
    const auto uv=panel.glassLocal(hit.point)/panel.halfGlass();
    if (!inside(uv,{1.001f,1.001f})) return false;
    s.u=std::uint8_t(std::lround(128+127*uv.x)); s.v=std::uint8_t(std::lround(128+127*uv.y));
    s.breakAngle=s.angle; s.outward=glm::dot(direction,panel.outward)>0;
    s.breakTick=std::max(1u,tick); // Zero is reserved for restored, settled debris.
    apply(s);
    breaks_.push_back(hit.point);
    return true;
}
std::vector<glm::vec3> WindowLayer::takeBreaks() {
    std::vector<glm::vec3> result;
    result.swap(breaks_);
    return result;
}
std::vector<std::uint32_t> WindowLayer::intactLeaves(glm::vec3 eye,float reach) const {
    std::vector<std::uint32_t> ids;
    for (auto first:query(eye-reach,eye+reach,cells_)) {
        const auto& b=building(first);
        if (!detailed(b,{eye})) continue;
        for (auto id=first;id<=first+unsigned(b.paired);++id)
            if (!state(id).broken()) ids.push_back(id);
    }
    return ids;
}
bool WindowLayer::impact(glm::vec3 p,glm::vec3 direction,float speed,float mass,std::uint32_t tick) {
    // Require a sharp normal hit with at least 8 J. Leaning or a slow shove
    // must not break glass, even with a very heavy body.
    if (!hardImpact(speed,mass) || views_.empty()) return false;
    for (const auto first:query(p,p,cells_)) {
        const auto& b=building(first);
        if (!active(b)) continue;
        for (auto id=first;id<=first+unsigned(b.paired);++id) {
            const auto panel=leaf(id);
            if (std::abs(glm::dot(p-panel.center,panel.outward))>.055f ||
                std::abs(glm::dot(direction,panel.outward))<.5f) continue;
            if (shatter({id,p,0,true},direction,tick)) return true;
        }
    }
    return false;
}
} // namespace viewer
