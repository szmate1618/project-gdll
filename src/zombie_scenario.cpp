#include "zombie_models.hpp"
#include "zombie_scenario.hpp"
#include "scenario_coordinates.hpp"
#include "scenario_density.hpp"
#include "zombie_navigation.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>

namespace viewer {
namespace {
constexpr float radius = ZombieCrowd::bodyRadius, height = ZombieCrowd::bodyHeight;
constexpr float spawnSpacing = radius * 2 + .002f;
constexpr std::size_t perZombieAttempts = 4096, totalAttemptLimit = 1'000'000;

class Random {
public:
    explicit Random(std::uint32_t seed) : engine_(seed) {}
    void startGroup(std::uint32_t seed, const std::string& name) {
        // One 32-bit seed followed by unsigned UTF-8 bytes. std::hash would
        // make repeatability dependent on the platform and standard library.
        std::vector<std::uint32_t> key{seed};
        for (const unsigned char byte : name) key.push_back(byte);
        std::seed_seq stream(key.begin(), key.end());
        engine_.seed(stream);
    }
    // Explicit conversion keeps seeded samples independent of the standard
    // library's distribution implementation, including zero but excluding one.
    double unit() { return double(engine_()) / 4294967296.; }
private:
    std::mt19937 engine_;
};

glm::vec2 sampleRectangle(const ScenarioCoordinates& coordinates, Random& random) {
    const double x = random.unit(), y = random.unit();
    return coordinates.sample(x, y);
}

glm::vec2 sampleDensity(const ScenarioDensity& density, Random& random) {
    // Keep RNG evaluation order explicit for repeatability across compilers.
    const double selection = random.unit(), x = random.unit(), z = random.unit();
    return density.sample(selection, x, z);
}

// Try the intended target, then increasingly distant rings. This is a bounded
// discrete search, not an exact geometric nearest-point query. Every probe uses
// the same constraints and consumes the existing endpoint attempt budgets.
template<class ValidPosition>
std::optional<glm::vec3> nearbyPosition(glm::vec2 target, float searchRadius, Random& random,
    std::size_t& attempts, std::size_t& totalAttempts, const ValidPosition& valid) {
    const auto available = [&] { return attempts < perZombieAttempts && totalAttempts < totalAttemptLimit; };
    const auto probe = [&](glm::vec2 point) {
        ++attempts;
        ++totalAttempts;
        return valid(point);
    };
    if (!available()) return std::nullopt;
    if (auto feet = probe(target)) return feet;
    if (searchRadius == 0 || !available()) return std::nullopt;
    constexpr double tau = 6.283185307179586;
    double phase = random.unit() * tau;
    for (double distance = std::min(.25, double(searchRadius)); available();) {
        const int probes = int(std::clamp(std::ceil(tau * distance / .5), 8.0, 64.0));
        for (int i = 0; i < probes && available(); ++i) {
            const double angle = phase + tau * i / probes;
            const glm::vec2 point(glm::dvec2(target) + distance * glm::dvec2(std::cos(angle), std::sin(angle)));
            // Float rounding must not extend the authored maximum adjustment.
            if (glm::distance(glm::dvec2(point), glm::dvec2(target)) > searchRadius) continue;
            if (auto feet = probe(point)) return feet;
        }
        if (distance == searchRadius) break;
        distance = std::min(double(searchRadius), distance * 1.5);
        phase += 2.399963229728653; // Rotate rings to avoid aligned radial gaps.
    }
    return std::nullopt;
}

class SpawnOccupancy {
public:
    bool clear(glm::vec2 p) const {
        const auto center = cell(p);
        for (int x = -1; x <= 1; ++x) for (int z = -1; z <= 1; ++z) {
            const auto found = cells_.find({center.first + x, center.second + z});
            if (found == cells_.end()) continue;
            for (const auto other : found->second)
                if (glm::length(p - other) < spawnSpacing) return false;
        }
        return true;
    }
    void add(glm::vec2 p) { cells_[cell(p)].push_back(p); }
private:
    using Cell = std::pair<double, double>;
    static Cell cell(glm::vec2 p) {
        return {std::floor(double(p.x) / spawnSpacing), std::floor(double(p.y) / spawnSpacing)};
    }
    std::map<Cell, std::vector<glm::vec2>> cells_;
};

std::optional<glm::vec3> safeFeet(glm::vec2 p, const CollisionWorld& world, const Model& scene) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return std::nullopt;
    const auto ground = world.groundAt(p.x, p.y, scene.boundsMin.y - height - 1,
        scene.boundsMax.y + height + 1, world.stats().terrainTriangles != 0);
    if (!ground || ground->normal.y < std::cos(glm::radians(25.f))) return std::nullopt;
    const glm::vec3 feet(p.x, ground->height, p.y);
    // Preserve rendered-triangle feet. Only the collision probe is raised for
    // rounded-capsule tangency on slopes, as in ordinary zombie placement.
    const auto probe = feet + glm::vec3(0, radius * (1 / ground->normal.y - 1) + .01f, 0);
    if (world.insideBuilding(probe, radius, height)) return std::nullopt;
    for (const auto& contact : world.contacts(probe, radius, height, .002f, .05f))
        if (contact.depth > .005f) return std::nullopt;
    return feet;
}

class NavmeshSampler {
public:
    explicit NavmeshSampler(const navmesh_path::Mesh& mesh) : components_(mesh.componentCount()) {
        for (std::uint32_t id = 0; id < mesh.polygons().size(); ++id) {
            const auto& polygon = mesh.polygons()[id];
            auto& component = components_[mesh.component(id)];
            const auto a = mesh.vertices()[mesh.edges()[polygon.firstEdge].vertex];
            for (std::uint32_t corner = 1; corner + 1 < polygon.edgeCount; ++corner) {
                const auto b = mesh.vertices()[mesh.edges()[polygon.firstEdge + corner].vertex];
                const auto c = mesh.vertices()[mesh.edges()[polygon.firstEdge + corner + 1].vertex];
                const double area = std::abs((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)) * .5;
                if (area <= 0) continue;
                component.area += area;
                component.triangles.push_back({a, b, c, component.area});
            }
        }
        for (const auto& component : components_) {
            totalArea_ += component.area;
            cumulativeAreas_.push_back(totalArea_);
        }
        if (!(totalArea_ > 0) || !std::isfinite(totalArea_))
            throw std::runtime_error("Cannot sample scenario endpoints: navmesh has no finite area");
    }
    glm::vec2 sample(Random& random) const {
        const auto found = std::upper_bound(cumulativeAreas_.begin(), cumulativeAreas_.end(),
                                           random.unit() * totalArea_);
        return sample(static_cast<std::uint32_t>(found - cumulativeAreas_.begin()), random);
    }
    glm::vec2 sample(std::uint32_t componentId, Random& random) const {
        const auto& component = components_.at(componentId);
        if (component.triangles.empty() || !std::isfinite(component.area))
            throw std::runtime_error("Cannot sample a scenario destination: navmesh component has no finite area");
        const double area = random.unit() * component.area;
        auto found = std::lower_bound(component.triangles.begin(), component.triangles.end(), area,
            [](const Triangle& triangle, double value) { return triangle.cumulativeArea < value; });
        if (found == component.triangles.end()) found = component.triangles.end() - 1;
        const double along = std::sqrt(random.unit()), across = random.unit();
        return {float(found->a.x * (1 - along) + found->b.x * along * (1 - across) + found->c.x * along * across),
                float(found->a.z * (1 - along) + found->b.z * along * (1 - across) + found->c.z * along * across)};
    }
private:
    struct Triangle { navmesh_path::Point a, b, c; double cumulativeArea; };
    struct Component { std::vector<Triangle> triangles; double area = 0; };
    std::vector<Component> components_;
    std::vector<double> cumulativeAreas_;
    double totalArea_ = 0;
};

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
}

bool ZombieSpawnExclusion::excludes(glm::vec2 point, ZombieScenarioMovement movement) const {
    if (radius <= 0) return false;
    const auto inside = [&](glm::vec2 origin) { return glm::distance(point, origin) < radius; };
    return inside(center) || (movement == ZombieScenarioMovement::idle &&
        std::any_of(idleCenters.begin(), idleCenters.end(), inside));
}

ZombieScenarioPopulation generateZombieScenario(const CollisionWorld& world, const Model& scene,
                                               const navmesh_path::Mesh* mesh,
                                               const ZombieScenarioConfig& config,
                                               std::size_t survivors, const ZombieSpawnExclusion& exclusion) {
    const auto count = config.count(survivors);
    if (!finite(scene.boundsMin) || !finite(scene.boundsMax) ||
        glm::any(glm::greaterThan(scene.boundsMin, scene.boundsMax)) || !world.stats().triangles)
        throw std::runtime_error("Cannot load zombie scenario: scene has no valid ground bounds");
    const bool needsNavigation = config.needsNavigation();
    if (needsNavigation && (!mesh || mesh->polygons().empty()))
        throw std::runtime_error("Cannot load zombie scenario: travel hordes require a nonempty navmesh");
    const auto seed = config.seed ? *config.seed : std::random_device{}();
    Random random(seed);
    std::optional<NavmeshSampler> sampler;
    if (needsNavigation) sampler.emplace(*mesh);
    SpawnOccupancy occupancy;
    std::optional<SpawnOccupancy> goals;
    if (config.version >= namedZombieGroupsVersion && needsNavigation) goals.emplace();
    ZombieScenarioPopulation result;
    result.placements.reserve(count);
    result.destinations.reserve(count);
    std::size_t spawnAttempts = 0, destinationAttempts = 0;
    const ZombieHordeConfig::Rectangle mapBounds{scene.boundsMin.x, scene.boundsMin.z,
                                                scene.boundsMax.x, scene.boundsMax.z};
    for (const auto& horde : config.hordes) {
        if (config.version >= namedZombieGroupsVersion) random.startGroup(seed, horde.name);
        const auto members = horde.countFor(survivors);
        const bool travel = horde.movement == ZombieScenarioMovement::travel;
        const auto spawnBounds = horde.spawn.value_or(mapBounds);
        const auto destinationBounds = horde.destination.value_or(mapBounds);
        const ScenarioCoordinates spawnCoordinates(spawnBounds);
        std::vector<ScenarioCoordinates> stops;
        if (horde.destinations.empty()) stops.emplace_back(destinationBounds);
        else for (const auto& bounds : horde.destinations) stops.emplace_back(bounds);
        const bool returning = horde.routeMode != ZombieRouteMode::once;
        std::optional<ScenarioDensity> spawnDensity, destinationDensity;
        try {
            if (!horde.spawnDensity.empty()) spawnDensity.emplace(horde.spawnDensity, spawnBounds);
            if (!horde.destinationDensity.empty()) destinationDensity.emplace(horde.destinationDensity, destinationBounds);
        } catch (const std::exception& error) {
            throw std::runtime_error("Zombie horde '" + horde.name + "': " + error.what());
        }
        const auto densityDescription = [](const std::filesystem::path& path) {
            return path.empty() ? std::string{} : " using density image '" + path.u8string() + "'";
        };
        const auto pickDestination = [&](std::size_t id, std::size_t stop, glm::vec2 spawn, std::uint32_t component) {
            const auto& coordinates = stops[stop];
            const auto valid = [&](glm::vec2 p) -> std::optional<glm::vec3> {
                if (!coordinates.contains(p) || (destinationDensity && !destinationDensity->allows(p)) ||
                    (goals && !goals->clear(p)) || glm::length(p - spawn) <= 1e-4f)
                    return std::nullopt;
                const auto polygon = mesh->locate({p.x, p.y});
                if (polygon == navmesh_path::noPolygon || mesh->component(polygon) != component) return std::nullopt;
                return safeFeet(p, world, scene);
            };
            const bool bounded = horde.destination || !horde.destinations.empty();
            std::size_t attempts = 0;
            while (attempts < perZombieAttempts && destinationAttempts < totalAttemptLimit) {
                const auto target = destinationDensity ? sampleDensity(*destinationDensity, random) :
                    (bounded ? sampleRectangle(coordinates, random) : sampler->sample(component, random));
                const auto feet = nearbyPosition(target, horde.placementSearchRadius, random, attempts, destinationAttempts, valid);
                if (feet) {
                    if (goals) goals->add({feet->x,feet->z});
                    return *feet;
                }
            }
            throw std::runtime_error("Cannot pick a safe reachable destination in the destination region for zombie " +
                std::to_string(id + 1) + " in horde '" + horde.name + "', stop " + std::to_string(stop + 1) +
                ": sampling/nearby search exhausted" + densityDescription(horde.destinationDensity));
        };
        for (std::size_t id = 0; id < members; ++id) {
            std::optional<glm::vec3> spawn;
            std::size_t attempts = 0;
            while (attempts < perZombieAttempts && spawnAttempts < totalAttemptLimit) {
                const auto target = spawnDensity ? sampleDensity(*spawnDensity, random) :
                    (horde.spawn || !travel ? sampleRectangle(spawnCoordinates, random) : sampler->sample(random));
                spawn = nearbyPosition(target, horde.placementSearchRadius, random, attempts, spawnAttempts,
                    [&](glm::vec2 p) -> std::optional<glm::vec3> {
                        if (!spawnCoordinates.contains(p) || (spawnDensity && !spawnDensity->allows(p)) ||
                            exclusion.excludes(p, horde.movement) ||
                            !occupancy.clear(p) || (returning && !goals->clear(p))) return std::nullopt;
                        if (travel && mesh->locate({p.x, p.y}) == navmesh_path::noPolygon) return std::nullopt;
                        return safeFeet(p, world, scene);
                    });
                if (spawn) break;
            }
            if (!spawn)
                throw std::runtime_error("Cannot place zombie " + std::to_string(id + 1) + " of " +
                    std::to_string(members) + " in horde '" + horde.name +
                    "': sampling/nearby search exhausted; spawn region has insufficient safe nonoverlapping " +
                    (travel ? "navmesh ground" : "ground") +
                    (exclusion.radius > 0 ? " outside the spawn exclusion" : "") + densityDescription(horde.spawnDensity));
            result.destinations.emplace_back();
            if (travel) {
                const glm::vec2 origin(spawn->x, spawn->z);
                const auto component = mesh->component(mesh->locate({origin.x, origin.y}));
                // A returning walker needs its original spot free as a goal too.
                if (returning) goals->add(origin);
                result.destinations.back() = pickDestination(id, 0, origin, component);
                if (returning || stops.size() > 1) {
                    result.continuations.push_back({result.placements.size(), horde.routeMode, {}});
                    auto& remaining = result.continuations.back().remaining;
                    remaining.reserve(stops.size() - 1);
                    for (std::size_t stop = 1; stop < stops.size(); ++stop)
                        remaining.push_back(pickDestination(id, stop, origin, component));
                }
            }
            occupancy.add({spawn->x, spawn->z});
            result.placements.push_back(glm::rotate(glm::translate(glm::mat4(1), *spawn),
                float(random.unit() * 6.283185307179586), glm::vec3(0, 1, 0)));
        }
    }
    return result;
}

ZombieScenarioPopulation generateZombieScenario(const CollisionWorld& world, const Model& scene,
                                               const navmesh_path::Mesh& mesh,
                                               const ZombieScenarioConfig& config, std::size_t survivors,
                                               const ZombieSpawnExclusion& exclusion) {
    return generateZombieScenario(world, scene, &mesh, config, survivors, exclusion);
}

void deployZombieScenario(ZombieLayer& layer, const ZombieScenarioPopulation& population, std::size_t first) {
    if (first > layer.instances.size() || population.placements.size() > layer.instances.size() - first ||
        population.placements.size() != population.destinations.size())
        throw std::invalid_argument("Scenario population does not fit the reserved zombie slots");
    for (std::size_t i = 0; i < population.placements.size(); ++i)
        layer.respawnZombie(first + i, population.placements[i]);
    layer.setScenarioRoutes(population.destinations, population.continuations, first);
}

ZombieLayer loadZombieScenario(const std::filesystem::path& source,
                              const CollisionWorld& world, const Model& scene,
                              const std::filesystem::path& navmeshPath,
                              const ZombieScenarioConfig& config, std::size_t dormant) {
    const auto count = config.count() + dormant;
    ZombieModelLoad models(count ? zombieModelFiles(source) : std::vector<std::filesystem::path>{}, count, false);
    return loadZombieScenario(models, world, scene, navmeshPath, config, dormant);
}

ZombieLayer loadZombieScenario(ZombieModelLoad& models,
                              const CollisionWorld& world, const Model& scene,
                              const std::filesystem::path& navmeshPath,
                              const ZombieScenarioConfig& config, std::size_t dormant) {
    std::unique_ptr<ZombieNavigation> navigation;
    if (config.needsNavigation()) navigation = std::make_unique<ZombieNavigation>(navmeshPath, config.count() + dormant);
    auto population = generateZombieScenario(world, scene, navigation ? &navigation->mesh() : nullptr, config);
    auto layer = models.place(population.placements, false, dormant);
    if (navigation) {
        layer.enableNavigation(std::move(navigation));
        layer.setScenarioRoutes(population.destinations, population.continuations);
    }
    return layer;
}
} // namespace viewer
