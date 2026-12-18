#pragma once

#include "model.hpp"
#include "window_state.hpp"
#include <array>
#include <glm/gtc/quaternion.hpp>
#include <map>
#include <string>

namespace viewer {
class CollisionWorld;
class FloorplanLayer;
class WindowLayer;

// The durable record is the break on the sash. Only the local, visible
// neighborhood needs actual triangles, reconstructed from the impact seed.
class WindowShards {
public:
    // Each visible leaf has a stable vertex range for up to eight fragments.
    // Only indexed vertices are live. Indices preserve transparent draw order.
    static constexpr std::uint32_t verticesPerLeaf = 8*9;
    bool update(const CollisionWorld& world,const FloorplanLayer* floors,glm::vec3 eye,double seconds);
    const Primitive& mesh() const { return mesh_; }
    const auto& changedRanges() const { return changedRanges_; }
    bool indicesChanged() const { return indicesChanged_; }
private:
    struct Flight {
        glm::vec3 start, landing;
        glm::quat initial, final;
        std::array<glm::vec2,3> offsets;
        float duration, tint;
        std::uint32_t tick;
    };
    struct Pane {
        WindowState state;
        std::uint32_t first = UINT32_MAX, count = 0;
        std::vector<Flight> flights;
    };
    struct Support { glm::vec3 minimum, maximum; };
    void select(const WindowLayer*,glm::vec3 eye);
    std::vector<Support> changedFloors(const FloorplanLayer*);
    void prepare(const CollisionWorld&,const FloorplanLayer*,Pane&);
    void animate(Pane&,double seconds);
    Primitive mesh_;
    const WindowLayer* source_=nullptr;
    const FloorplanLayer* floors_=nullptr;
    glm::vec3 center_{0};
    std::uint64_t revision_=0, floorRevision_=0;
    std::map<std::string,Support> supports_;
    std::vector<WindowState> candidates_, visible_;
    std::vector<Pane> panes_;
    std::vector<std::uint32_t> freeRanges_, changedRanges_;
    bool indicesChanged_=false, falling_=false;
};
} // namespace viewer
