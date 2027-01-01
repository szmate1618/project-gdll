#pragma once

#include "window_state.hpp"
#include "collision_box.hpp"
#include "door_collision.hpp"
#include "model_visibility.hpp"
#include <cmath>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace viewer {
class CollisionWorld;
struct WindowOpening {
    glm::vec3 center;
    glm::vec2 normal; // Unit outward X/Z in the transformed map.
    float width, height;
    std::uint32_t building;
    glm::vec3 outward() const { return {normal.x,0,normal.y}; }
    glm::vec3 right() const { return {normal.y,0,-normal.x}; }
    float border() const { return .03f * glm::min(width,height); }
    glm::vec2 halfAperture() const { return .5f * glm::vec2(width,height) - border(); }
};
struct WindowBuilding {
    std::string name;
    std::size_t wall, draw;
    VisibilityBounds bounds;
    float distance;
    bool paired;
    std::uint32_t first, end;
    std::uint64_t revision = 0;
    std::vector<std::uint32_t> modified;
    std::uint64_t cutRevision = 0;
};
struct WindowGap {
    float left, right, halfHeight; // Clear span in metres in the leaf's local plane.
    bool contains(glm::vec2 p) const {
        return p.x>=left && p.x<=right && std::abs(p.y)<=halfHeight;
    }
};
struct WindowLeaf {
    glm::vec3 center, right, outward;
    float width, height, rail;
    float glassOffset; // Along right, towards the hinge on a paired sash.
    WindowGap brokenGap; // Includes the meeting stile, which breaks away with the glass.
    glm::vec3 point(float x, float y) const { return center + x*right + glm::vec3(0,y,0); }
    glm::vec2 local(glm::vec3 p) const { return {glm::dot(p-center,right),p.y-center.y}; }
    glm::vec3 glassPoint(float x, float y) const { return point(x+glassOffset,y); }
    glm::vec2 glassLocal(glm::vec3 p) const { return local(p)-glm::vec2(glassOffset,0); }
    glm::vec2 halfGlass() const { return {.5f*width-rail-std::abs(glassOffset),.5f*height-rail}; }
    template<class Visit> void visitBrokenRails(Visit visit) const {
        const float x=.5f*width, y=.5f*height;
        const auto& gap=brokenGap;
        if (gap.left>-x) visit(-x,gap.left,-y,y);
        if (gap.right<x) visit(gap.right,x,-y,y);
        visit(gap.left,gap.right,-y,-gap.halfHeight);
        visit(gap.left,gap.right,gap.halfHeight,y);
    }
    CollisionBox box() const;
};
struct WindowHit {
    std::uint32_t id;
    glm::vec3 point;
    float distance;
    bool glass;
};
struct WindowChange { WindowState state; std::uint64_t revision; };
struct WindowView { glm::vec3 eye; float projectionY = 1.7320508f; };
struct MasonryFace {
    CollisionFace vertices;
    glm::vec3 low, high;
};

// Immutable opening descriptors, sparse changed leaves. Closed intact glass is
// already covered by the original solid wall. No body or per-step scan per pane.
class WindowLayer {
public:
    explicit WindowLayer(Model& model);
    std::size_t size() const { return openings_.size(); }
    const WindowOpening& opening(std::uint32_t id) const { return openings_.at(id/2); }
    const WindowBuilding& building(std::uint32_t id) const { return buildings_.at(opening(id).building); }
    const WindowBuilding* forDraw(std::size_t draw) const;
    bool present(std::uint32_t id) const;
    WindowState state(std::uint32_t id) const;
    WindowLeaf leaf(std::uint32_t id, std::uint16_t angle) const;
    WindowLeaf leaf(std::uint32_t id) const { return leaf(id,state(id).angle); }
    bool detailed(const WindowBuilding& building, WindowView view) const;
    void setObservers(std::vector<WindowView> observers);
    bool active(const WindowBuilding& building) const;
    float projectionAt(glm::vec3 eye) const;
    // The wall cut excludes the fixed outer frame. Moving leaves are tested separately.
    bool aperture(std::size_t wall, glm::vec3 point, WindowView view) const;
    std::optional<WindowHit> pick(glm::vec3 eye, glm::vec3 direction, float reach, bool grab) const;
    std::optional<WindowHit> movedHit(WindowView view, glm::vec3 direction, float reach) const;
    std::optional<WindowHit> wallHit(std::size_t wall, glm::vec3 p, WindowView view) const;
    bool shatter(const WindowHit& hit, glm::vec3 direction, std::uint32_t tick);
    // Only successful local impacts, never replicated or restored states.
    std::vector<glm::vec3> takeBreaks();
    std::vector<std::uint32_t> intactLeaves(glm::vec3 eye,float reach) const;
    static bool hardImpact(float speed,float mass) { return speed>=2.5f && mass*speed*speed>=16.f; }
    bool impact(glm::vec3 p, glm::vec3 direction, float speed, float mass, std::uint32_t tick);
    void setAngle(std::uint32_t id, float degrees);
    void apply(WindowState state);
    void reset();
    std::uint64_t revision() const { return revision_; }
    const auto& changes() const { return changes_; } // Revision -> ID, newest entry per leaf.
    bool hasCutouts() const { return !changedCells_.empty(); }
    // Conservative upper bound, including the fixed border. If any aperture
    // could fit the body, use the detailed wall and frame queries.
    bool blocksWalkingHeight(float height) const {
        return cutHeights_.empty() || height>cutHeights_.rbegin()->first;
    }
    // All openings, including intact facades. One ID per opening, even for paired leaves.
    std::vector<std::uint32_t> nearbyOpenings(glm::vec3 low,glm::vec3 high) const { return query(low,high,cells_); }
    std::vector<std::uint32_t> nearby(glm::vec3 low, glm::vec3 high) const;
    std::vector<std::uint32_t> nearbySwung(glm::vec3 low, glm::vec3 high) const;
    std::vector<CollisionBox> colliders(std::uint32_t id, std::uint16_t angle) const;
    std::vector<CollisionBox> colliders(std::uint32_t id) const { return colliders(id,state(id).angle); }
    // Null means use the original solid face. A cut can leave zero triangles.
    // Borrowed by synchronous queries until a window or observer update.
    const std::vector<MasonryFace>* masonry(const StaticCollisionFace& face) const;
private:
    struct WallCuts {
        std::vector<DoorOpening> openings;
        std::unordered_map<std::size_t,std::vector<MasonryFace>> faces;
    };
    WallCuts& wallCuts(const WindowBuilding& building) const;
    mutable std::unordered_map<std::size_t,WallCuts> cuts_;
    std::vector<WindowOpening> openings_;
    std::vector<WindowBuilding> buildings_;
    std::vector<std::uint32_t> byDraw_;
    std::unordered_map<std::uint32_t,WindowChange> modified_;
    std::map<std::uint64_t,std::uint32_t> changes_;
    std::vector<glm::vec3> breaks_;
    std::uint64_t revision_ = 0;
    std::vector<WindowView> views_;
    // Keep swinging panels separate so walkers can skip every flush broken
    // frame, even when a window elsewhere on the map is open.
    using Cells=std::unordered_map<std::int64_t,std::vector<std::uint32_t>>;
    Cells cells_, changedCells_, swungCells_;
    std::map<float,std::size_t> cutHeights_;
    float padding_ = 0;
    std::vector<std::uint32_t> query(glm::vec3 low,glm::vec3 high,const Cells& grid) const;
};
} // namespace viewer
