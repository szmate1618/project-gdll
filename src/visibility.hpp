#pragma once

#include <array>
#include <functional>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace viewer {

// Axis-aligned world-space meters, with Y up.
struct VisibilityBounds {
    glm::vec3 minimum{0.0f};
    glm::vec3 maximum{0.0f};
};

// World X/Z meters, unlimited vertically. Bounds tests retain intersecting
// geometry, including crowns rooted outside the circle.
struct HorizontalVisibilityRange {
    glm::vec2 center{0};
    float radius = 50;
    bool intersects(const VisibilityBounds& bounds) const;
    bool contains(const VisibilityBounds& bounds) const;
};

class Frustum {
public:
    enum class Relation { Outside, Intersecting, Inside };
    // Extracts OpenGL clip planes from a projection * view matrix.
    explicit Frustum(const glm::mat4& projectionView);
    Relation classify(const glm::vec3& minimum, const glm::vec3& maximum) const;
    bool intersects(const glm::vec3& minimum, const glm::vec3& maximum) const;
    bool intersectsSphere(glm::vec3 center, float radius) const;
    // Conservative intersection with a finite cone, optionally truncated at
    // the near end. Axis is a unit vector from the near disk to the base.
    bool intersectsCone(glm::vec3 start, glm::vec3 axis, float length, float baseRadius,
                        float startRadius = 0.f) const;

private:
    friend class VisibilityIndex;
    friend class ZombieGpuCrowd;
    friend class GpuTrees;
    friend class FrustumMotion;
    template<bool Temporal>
    Relation classify(const glm::vec3& minimum, const glm::vec3& maximum,
                      std::uint8_t* lastRejectingPlane, std::size_t& testedPlanes,
                      std::size_t& temporalRejects) const;
    std::array<glm::vec4, 6> planes_{};
    std::array<glm::vec3, 6> absoluteNormals_{};
};

struct VisibilityStats {
    std::size_t testedNodes = 0;
    std::size_t testedInstances = 0;
    std::size_t testedPlanes = 0;
    // First-plane rejects on the hinted path, including its initial plane 0.
    std::size_t temporalRejects = 0;
};

// Caller-owned plane-order hints, one per view/pass (or concurrent query).
// Every visibility decision still uses the current frustum and range.
class VisibilityQueryState {
private:
    friend class VisibilityIndex;
    std::vector<std::uint8_t> nodePlanes_;
    std::vector<std::uint8_t> instancePlanes_;
    std::array<glm::vec4, 6> previousPlanes_{};
    bool initialized_ = false;
};

class VisibilitySubset;

// Median-split BVH with optional leaf refits. Query clears visible and returns
// original bounds indices, retaining intersecting bounds conservatively.
class VisibilityIndex {
public:
    VisibilityIndex() = default;
    explicit VisibilityIndex(const std::vector<VisibilityBounds>& bounds);
    std::size_t size() const { return bounds_.size(); }
    std::uint64_t revision() const { return revision_; }
    const VisibilityBounds& bounds(std::size_t id) const { return bounds_.at(id); }
    // Optional horizontal range is enforced even when frustum culling is off.
    // History tries the previous rejecting plane first; large view/projection
    // changes use fixed order for the current query. Disabled frustum culling
    // leaves history untouched.
    VisibilityStats query(const glm::mat4& projectionView,
                          std::vector<std::size_t>& visible,
                          const HorizontalVisibilityRange* range = nullptr,
                          bool frustumCulling = true,
                          VisibilityQueryState* temporal = nullptr) const;
    // Camera queries that can reject entire subtrees. The callback sees
    // all original item IDs so a mixed node can protect non-static items.
    using Prune = std::function<bool(const VisibilityBounds&, const std::size_t*, std::size_t)>;
    VisibilityStats queryPruned(const glm::mat4& projectionView, std::vector<std::size_t>& visible,
                                const Prune& prune) const;
    // Refit a moved bound without changing IDs/topology. Returns false for an
    // unchanged bound. Reconstruct the index when its population changes.
    bool update(std::size_t instance, const VisibilityBounds& bounds);
    // Intersect both a frustum and a world-space region during BVH traversal.
    VisibilityStats query(const glm::mat4& projectionView, const VisibilityBounds& region,
                          std::vector<std::size_t>& visible) const;
    // Exact AABB overlap, including touching boundaries and point queries.
    VisibilityStats query(const VisibilityBounds& region,
                          std::vector<std::size_t>& visible) const;
    // Append without allocating a temporary result, for queries over disjoint
    // indexes. Appended indices still refer to this index's source bounds.
    VisibilityStats appendQuery(const glm::mat4& projectionView,
                                std::vector<std::size_t>& visible,
                                const HorizontalVisibilityRange* range = nullptr,
                                bool frustumCulling = true,
                                VisibilityQueryState* temporal = nullptr) const;

private:
    friend class VisibilitySubset;
    friend class GpuTrees;
    friend class FrustumCache;
    static constexpr std::size_t leafCapacity = 32;
    static_assert(leafCapacity <= 32, "VisibilitySubset stores one 32-bit mask per leaf");
    // Returns the number of input IDs consumed. Scalar code handles the rest.
    std::size_t testPackets(const Frustum& frustum, const HorizontalVisibilityRange* range,
                            const std::size_t* ids, std::size_t count, std::uint8_t* hints,
                            std::vector<std::size_t>& visible, VisibilityStats& stats) const;
    struct Node {
        VisibilityBounds bounds;
        std::size_t first = 0, count = 0, left = 0, right = 0, parent = 0;
    };
    std::size_t build(std::size_t first, std::size_t count);
    template<bool PlaneHints, bool Pruning = false, bool Filtered = false>
    void visit(std::size_t index, const Frustum* frustum, const HorizontalVisibilityRange* range,
               std::vector<std::size_t>& visible, VisibilityStats& stats,
               VisibilityQueryState* temporal, const VisibilityBounds* region = nullptr,
               const Prune* prune = nullptr, const VisibilitySubset* subset = nullptr) const;
    void visit(std::size_t index, const VisibilityBounds& region,
               std::vector<std::size_t>& visible, VisibilityStats& stats) const;
    std::vector<VisibilityBounds> bounds_;
    std::vector<std::size_t> order_;
    std::vector<Node> nodes_;
    std::vector<std::size_t> leafForInstance_;
    // Copies may share a cache until either index is refitted or replaced.
    std::uint64_t revision_ = 0;
};

// A camera-only subset of an immutable visibility tree. The index must outlive
// the subset. Nonnegative owners start disabled, negative owners are always
// included. Switching a group updates only the leaves it touches and their
// ancestors. Other views, including shadows, continue to use the full tree.
class VisibilitySubset {
public:
    VisibilitySubset(const VisibilityIndex& index, const std::vector<int>& owners);
    void setEnabled(int owner, bool enabled);
    VisibilityStats query(const glm::mat4& projectionView, std::vector<std::size_t>& visible) const;
private:
    friend class VisibilityIndex;
    struct Row { std::size_t count = 0; std::uint32_t mask = 0; };
    struct Slot { std::size_t leaf; std::uint32_t mask; unsigned count; };
    void adjust(std::size_t node, std::size_t amount, bool add);
    const VisibilityIndex* index_;
    std::vector<Row> rows_;
    std::vector<std::vector<Slot>> groups_;
};

} // namespace viewer
