#pragma once

#include "house_navigation.hpp"
#include "zombie_behavior.hpp"
#include <map>
#include <optional>
#include <unordered_map>

namespace viewer {
class FloorplanLayer;
class CollisionWorld;
class ZombieCrowd;
struct ZombieInstance;
struct AnimatedModel;

// Sparse active routes. Graphs are looked up by building/generation on each
// update, so streaming never leaves a borrowed graph pointer in an actor.
class ZombieHouseInvestigation {
public:
    void setFloorplans(const FloorplanLayer* floorplans);
    void updatePlayers(const ZombiePlayer& player, const std::vector<ZombiePlayer>* players);
    bool prepare(ZombieBehavior& behavior, glm::vec3 feet);
    // Keep local fence steering on the outdoor leg to the chosen entrance.
    std::optional<glm::vec3> streetApproach(std::size_t id) const;
    // With an attack model, also stop at arm's reach of a blocking door.
    bool move(ZombieBehavior& behavior, ZombieInstance& instance, float seconds,
              const CollisionWorld& world, ZombieCrowd& crowd,
              std::optional<glm::vec3>* doorContact = nullptr, const AnimatedModel* asset = nullptr);
    bool beginSearch(ZombieBehavior& behavior, const ZombieInstance& instance, double now);
    // Returns true when the search is over, including loss of the resident graph.
    bool stepSearch(ZombieBehavior& behavior, ZombieInstance& instance, float seconds, double now,
                    const CollisionWorld& world, ZombieCrowd& crowd, std::optional<glm::vec3>& doorContact,
                    const AnimatedModel* asset = nullptr);
    // True when this sound updated the remembered target.
    bool followNoise(ZombieBehavior& behavior, glm::vec3 feet, glm::vec3 sound, double now);
    void erase(std::size_t id) { routes_.erase(id); }
    void clear() { routes_.clear(); flights_.clear(); }
private:
    struct Search {
        double deadline = 0, scanStart = 0;
        glm::vec2 forward{0, 1};
        std::optional<std::size_t> previousCenter;
        unsigned roomsLeft = 0;
    };
    struct Progress {
        float bestDistance = -1;
        float stalled = 0;
        unsigned attempts = 0;
        std::optional<glm::vec3> sidestep;
    };
    struct Route {
        std::string house;
        std::uint64_t generation;
        glm::vec3 target;
        HouseNavigationPath path;
        std::size_t next = 0;
        bool pursuit = false;
        double approachCheckedSeconds = 0;
        Search search{};
        bool planned = false;
        Progress progress{};

        void replacePath(HouseNavigationPath replacement);
        void planInvestigation(const HouseNavigationGraph& graph, const ZombieBehavior& behavior,
                               glm::vec3 feet, const CollisionWorld& world);
        void recover(const HouseNavigationGraph& graph, const ZombieBehavior& behavior, glm::vec3 feet,
                     glm::vec3 waypoint, const CollisionWorld& world);
    };
    struct Flight {
        std::size_t owner;
        std::uint64_t step;
        float remaining, stalled = 0;
    };
    bool waitForStair(const Route& route, std::size_t id, glm::vec3 feet, float seconds);
    std::uint64_t step_ = 0;
    std::map<std::pair<std::uint64_t, std::size_t>, Flight> flights_;
    const FloorplanLayer* floorplans_ = nullptr;
    std::vector<std::string> playerHouses_;
    std::unordered_map<std::size_t, Route> routes_;
};

} // namespace viewer
