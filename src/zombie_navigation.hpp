#pragma once

#include "zombie_navmesh_search.hpp"
#include "zombie_path_follow.hpp"
#include "zombie_route.hpp"
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <filesystem>
#include <memory>
#include <string>

namespace viewer {
class CollisionWorld;

struct ZombieNavigationStats {
    std::uint64_t requests = 0, foundPaths = 0, failedPaths = 0;
    std::uint64_t steeringCalls = 0, obstacleTests = 0, velocitySamples = 0;
    std::uint64_t trunkOverflows = 0, meshRejectedCandidates = 0, blockedUpdates = 0;
    std::uint64_t movementValidationReuses = 0;
    std::uint64_t coverageRegionReuses = 0, coverageRegionBuilds = 0;
};

// Explicit route navigation, used by scenarios and independently by dog hunts.
// Construction loads or shares immutable mesh geometry and allocates
// one independent-search workspace, exactly10MB of path points and per-ID state.
// Configure only in standalone/server owners; replicated clients never enable it.
// IDs are stable indices in the owning actor population. That population must
// outlive ordinary calls; reconfigure after replacing/resizing it.
class ZombieNavigation {
public:
    explicit ZombieNavigation(navmesh_path::Mesh mesh, std::size_t population,
                              std::size_t trunkCapacity = 256);
    explicit ZombieNavigation(std::shared_ptr<const navmesh_path::Mesh> mesh, std::size_t population,
                              std::size_t trunkCapacity = 256);
    ZombieNavigation(const std::filesystem::path& meshPath, std::size_t population);
    ~ZombieNavigation();
    ZombieNavigation(const ZombieNavigation&) = delete;
    ZombieNavigation& operator=(const ZombieNavigation&) = delete;

    // Explicit bounded planning: calculate and retain a route now. Following
    // never starts searches; runtime callers own scheduling/retry budgets.
    // Returns false and releases the previous route on failure.
    bool plan(std::size_t id, glm::vec3 feet, glm::vec3 goal);
    // A speculative change of destination preserves the active route on failure.
    bool tryPlan(std::size_t id, glm::vec3 feet, glm::vec3 goal);
    // Cold scenario setup. Stops include spawn and any circular return.
    // Throws with the actor and leg on failure. Select the first leg on success.
    void planRoute(std::size_t id, ZombieRouteStop* stops, std::size_t count);
    // Select adjacent stops of this ID's preplanned route in either direction.
    void selectLeg(std::size_t id, const ZombieRouteStop& from, const ZombieRouteStop& to);
    // Follow only the stored route and goal; never start or retry a search.
    // Invalidated routes and overflowing local trunk queries stop safely.
    glm::vec2 follow(std::size_t id, glm::vec3 feet,
                     float speed, float seconds, const CollisionWorld& world);
    // X/Z offset to the next stored corner before avoidance, or zero without a leg.
    glm::vec2 waypointOffset(std::size_t id,glm::vec3 feet) const;
    // A local tangent around a trunk beside the stored leg. A nonzero
    // requested side retries only that side. Zero means choose either.
    bool trunkBypass(std::size_t id,glm::vec3 feet,const CollisionWorld& world,
                     int& side,glm::vec2& target);
    // Supply actual guarded motion, including crowd/terrain constraints.
    void recordMovement(std::size_t id, glm::vec3 before, glm::vec3 after, float seconds);
    steering::ApproximatePathStep advanceSleep(std::size_t id, glm::vec3 feet, float seconds,
        const std::vector<glm::vec3>& sleepers, float wakeRadius);
    void reset(std::size_t id);
    // Cold population replacement only: reset all routes and size fixed ID/path
    // storage. Allocations occur here, never in ordinary follow calls.
    void resetPopulation(std::size_t population);
    bool segmentClear(glm::vec3 a, glm::vec3 b) const;
    // Reuse this ID's most recent follow validation only for an exact X/Z match.
    // Changed collision/crowd steps receive the full mesh coverage check.
    bool movementClear(std::size_t id, glm::vec3 a, glm::vec3 b) const;
    const ZombieNavigationStats& stats() const;
    navmesh_path::Status lastStatus() const;
    const navmesh_path::Mesh& mesh() const;
    std::shared_ptr<const navmesh_path::Mesh> sharedMesh() const;
    std::uint64_t pathFor(std::size_t id) const;
    std::size_t pathArenaBytes() const;
    std::size_t pathUsedBytes() const;
    std::size_t capacity() const;
    const std::string& meshSha256() const;
    const std::string& sourceSha256() const;
private:
    bool tryPlanFirstLeg(std::size_t id, glm::vec3 feet, glm::vec3 goal, bool extendable);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
