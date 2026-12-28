#pragma once

#include "zombie_layer.hpp"
#include "zombie_scenario_config.hpp"

namespace viewer {
class ZombieModelLoad;
namespace navmesh_path { class Mesh; }

struct ZombieScenarioPopulation {
    std::vector<glm::mat4> placements;
    std::vector<std::optional<glm::vec3>> destinations; // First goal, null for idle members. IDs match placements.
    std::vector<ZombieRouteContinuation> continuations; // Sparse, in increasing placement ID order.
};

// Runtime X/Z metres. Applies only to initial placement, never to travel goals.
struct ZombieSpawnExclusion {
    glm::vec2 center{0};
    float radius = 0;
    // Apply the same clearance around these points for stationary groups only.
    std::vector<glm::vec2> idleCenters{};
    bool excludes(glm::vec2 point, ZombieScenarioMovement movement) const;
};

// Idle hordes sample safe rendered ground in their spawn rectangle or scene X/Z
// bounds, without touching navigation. Travel hordes use the navmesh and choose
// reachable destinations in their spawn's component. Bodies cannot overlap
// across either kind of horde. A null mesh is valid for idle-only scenarios.
// Optional density PNGs weight targets within the corresponding rectangle (or
// scene bounds). Nearby repair preserves all endpoint constraints and uses the
// same bounded attempt budgets, including for uniform placement. Version 8
// gives named groups separate random streams and reserves travel endpoints.
ZombieScenarioPopulation generateZombieScenario(const CollisionWorld& world, const Model& scene,
                                               const navmesh_path::Mesh* mesh,
                                               const ZombieScenarioConfig& config,
                                               std::size_t survivors = 1,
                                               const ZombieSpawnExclusion& exclusion = {});
ZombieScenarioPopulation generateZombieScenario(const CollisionWorld& world, const Model& scene,
                                               const navmesh_path::Mesh& mesh,
                                               const ZombieScenarioConfig& config,
                                               std::size_t survivors = 1,
                                               const ZombieSpawnExclusion& exclusion = {});

// Deploy into retired slots of an existing authority layer. Other slots, such
// as a campaign garrison or the interior reserve, have no scenario route.
void deployZombieScenario(ZombieLayer& layer, const ZombieScenarioPopulation& population,
                          std::size_t first = 0);

// Authoritative cold load: create the population, load its character assets,
// attach one shared navigation mesh and preplan only travel members when needed.
ZombieLayer loadZombieScenario(const std::filesystem::path& source,
                              const CollisionWorld& world, const Model& scene,
                              const std::filesystem::path& navmeshPath,
                              const ZombieScenarioConfig& config, std::size_t dormant = 0);
// Multiplayer starts reading characters while the scene is being built.
ZombieLayer loadZombieScenario(ZombieModelLoad& models,
                              const CollisionWorld& world, const Model& scene,
                              const std::filesystem::path& navmeshPath,
                              const ZombieScenarioConfig& config, std::size_t dormant = 0);

} // namespace viewer
