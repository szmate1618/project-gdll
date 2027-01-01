#pragma once

#include "zombie_doorway.hpp"
#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace viewer {
class CollisionWorld;

struct ZombieCrowdStats {
    std::size_t moves = 0, neighborChecks = 0, budgetStops = 0, emptySectorSkips = 0;
    std::size_t steeringChecks = 0;
    std::size_t reusedCells = 0, uncachedCells = 0;
};

// Simulation-thread upright body cylinders, in world X/Z meters, with feet Y.
// Independent of perception, terrain support, animation and rigid-body physics.
// Call constrain in stable ID order, then update with the committed feet. Idle
// and inactive living bodies remain indexed; corpses do not participate.
class ZombieCrowd {
public:
    static constexpr float bodyRadius = 0.30f;
    static constexpr float bodyHeight = 1.8f;
    static constexpr std::size_t neighborBudget = 64;

    // Both door aim and the first turn use the two-body cutoff. See
    // docs/FLOORPLANS.md#zombie-behavior-by-door-width before changing it.
    static constexpr bool isSingleFileDoor(float panelHalfWidth) {
        return panelHalfWidth < 2.f * bodyRadius;
    }

    ZombieCrowd() = default;
    ZombieCrowd(const ZombieCrowd& other);
    ZombieCrowd& operator=(const ZombieCrowd& other);
    ZombieCrowd(ZombieCrowd&&) noexcept = default;
    ZombieCrowd& operator=(ZombieCrowd&&) noexcept = default;

    void reset(std::size_t population);
    void update(std::size_t id, glm::vec3 feet);
    void erase(std::size_t id);
    void beginStep(float seconds = 0) { stats_ = {}; pushes_.clear(); doorways_.beginStep(seconds); }
    const ZombieCrowdStats& stats() const { return stats_; }
    // Strongest body obstruction since beginStep. The X/Z vector points
    // along the attempted step, scaled by the fraction lost to this body.
    // Borrowed until the next movement or membership change.
    struct Push { std::size_t from, against; glm::vec2 effort; };
    const Push* push(std::size_t id) const;
    // Bodies within 5 cm of contact, including stationary neighbours that
    // need no collision correction this step. Bounded by neighborBudget.
    void visitContacts(std::size_t id, const std::function<void(std::size_t)>& visit) const;
    // Preferred unit X/Z direction for direct pursuit. targetOffset is in
    // meters from the indexed feet. Uses only local body positions, with a
    // stable ID-based passing side; no visibility or scene queries. Collision
    // must still validate the result. Steering has its own neighborBudget.
    glm::vec2 chaseDirection(std::size_t id, glm::vec2 targetOffset);
    // A transient approach/exit/yield point for an open doorway. The caller
    // retains its original target and validates movement through collisions.
    std::optional<glm::vec3> doorwayDestination(std::size_t id, glm::vec3 target,
                                               const CollisionWorld& world);
    bool usingDoorway(std::size_t id) const { return doorways_.hasRequest(id); }
    // Sweep toward desired feet, recording blocks without moving indexed
    // bodies. The caller publishes accepted feet after scene collision.
    glm::vec3 constrain(std::size_t id, glm::vec3 desired);
    // Multiple short segments of one movement share the same neighbor budget.
    // The indexed body stays at its published position until the caller commits.
    glm::vec3 constrainFrom(std::size_t id, glm::vec3 start, glm::vec3 desired,
                            std::size_t& checks);

private:
    void recordPush(std::size_t id, std::size_t contact, glm::vec2 effort);
    void eraseBody(std::size_t id); // Grid relocation must retain passage requests.
    static constexpr double cellSize = 1.0;
    static constexpr std::size_t sectorCells = 8;
    struct Cell {
        double x = 0, z = 0;
        bool operator==(const Cell& other) const { return x == other.x && z == other.z; }
    };
    struct Hash { std::size_t operator()(const Cell& cell) const; };
    using Bucket = std::vector<std::size_t>;
    // One slot per 1 m cell. Known null slots cache empty searches. Nonempty
    // slots borrow the live vector in cells_, never its reallocatable data.
    struct Candidates {
        static_assert(sectorCells * sectorCells <= 64);
        std::array<const Bucket*, sectorCells * sectorCells> buckets{};
        std::uint64_t known = 0;
    };
    struct Sector {
        std::size_t population = 0;
        std::unique_ptr<Candidates> candidates;
        void setBucket(Cell sector, Cell cell, const Bucket* bucket);
    };
    struct Body {
        glm::vec3 feet{0};
        Cell cell, sector;
        Sector* owner = nullptr;
        std::size_t slot = 0;
        std::size_t pushIndex = SIZE_MAX;
        bool present = false;
    };
    bool isolated(const Body& body, Cell low, Cell high) const;
    const Bucket* candidateBucket(Cell cell, Candidates* table, std::size_t slot);
    std::unordered_map<Cell, Bucket, Hash> cells_;
    std::vector<Body> bodies_;
    std::vector<Push> pushes_; // Sparse, reused each step. No population-wide clearing.
    // Coarse counts certify empty fine-grid neighborhoods. Nodes stay valid
    // through map rehash; a live body owns one count in its referenced node.
    std::unordered_map<Cell, Sector, Hash> sectors_;
    ZombieCrowdStats stats_;
    ZombieDoorwayGuidance doorways_;
};

} // namespace viewer
