#pragma once
#include "campaign.hpp"
#include "campaign_checkpoint.hpp"
#include "collision_box.hpp"
#include <bitset>
#include <functional>
#include <map>
#include <random>
#include <set>

namespace multiplayer {
struct CampaignParticipant {
    glm::vec3 feet;
    bool alive;
    const viewer::PlayerInventory* inventory;
    const viewer::Weapons* weapons;
};
struct CampaignSpawn {
    glm::vec3 feet;
    std::optional<viewer::Item> equipped; // Personal gear for a new operator.
};

// One authority per named run. Placement is stable across retries with
// the same number of deployed survivors.
class CampaignSession {
public:
    CampaignSession(Scene& scene, const CampaignRun& run);
    void prepare(std::uint32_t mission, std::size_t players,
                 const CampaignCheckpoint* prior = nullptr, bool live = false);
    void capture(CampaignCheckpoint& state) const;
    std::uint64_t lastItemId() const { return scene_.groundItems->instances().lastSerial(); }
    // Placement only moves the controller. Only a fresh deployment calls
    // spawn to issue personal equipment and populate the chosen start.
    bool restorePosition(viewer::FPSController& controller, glm::vec3 savedFeet,
                         const std::vector<const viewer::FPSController*>& deployed) const;
    std::size_t placeAtStart(viewer::FPSController& controller,
                             const std::vector<const viewer::FPSController*>& deployed,
                             const std::vector<glm::vec3>& returnPoints, bool preferUnused) const;
    CampaignSpawn spawn(std::size_t slot, bool newOperator, const std::function<void()>& beforeIssue = {});
    bool update(const std::vector<CampaignParticipant>& players);
    bool requiresOnFootPickup(std::uint64_t groundId) const;
    void describe(MissionStatus& result, glm::vec3 feet, bool onFoot) const;
    const std::vector<std::string>& buildings() const { return buildings_; }
    std::map<std::string,viewer::CollisionBox> spawnClearance() const;
    glm::vec3 extraction() const { return mission_==0 ? escapeExit_ : checkpoint_; }
    glm::vec3 target() const { return target_; }
private:
    struct House {
        std::string name;
        glm::vec3 feet;
        viewer::CollisionBox tool;
        glm::vec3 spray;
        std::vector<glm::vec3> enemies;
    };
    struct Supply {
        std::string tag, name;
        std::size_t stop; // Zero is the original truck cache.
    };

    std::uint32_t seed(const std::string& name) const;
    void resolveMap();
    std::optional<House> startingLayout(const std::string& name,
        const std::map<std::size_t,std::vector<glm::vec3>>& positions,
        const std::vector<std::size_t>& rooms, std::mt19937& rng) const;
    void reserveHouses(std::vector<House>& options);
    void reserveGunHouses(const std::vector<House>& options);
    glm::vec3 startFeet(std::size_t slot) const;
    glm::vec3 ground(glm::vec2 point, float radius = .32f) const;
    void validateRoad(const viewer::VehicleConfig& truck) const;
    void prepareTruck();
    void spawnGroups(std::size_t deployed, std::size_t first);
    void updateGarrison();
    void prepareSupplies(bool resume);
    viewer::Item makeItem(const std::string& prototype);
    bool atExtraction(glm::vec3 feet) const;
    std::string missing(std::optional<std::size_t> stop = {}) const;

    Scene& scene_;
    const CampaignConfig& config_;
    std::string run_;
    std::uint32_t mission_ = 0;
    std::vector<House> houses_;
    std::vector<std::array<House,2>> gunHouses_; // Per start, first house also gets the shotgun.
    std::vector<std::string> buildings_;
    std::vector<glm::vec3> churchPoints_, entrances_, hqSpawns_, supplySpawns_;
    std::bitset<maxPlayers> initializedStarts_;
    glm::vec3 escapeExit_{0}, checkpoint_{0}, cache_{0}, church_{0}, target_{0};
    std::size_t truckType_ = 0;
    std::optional<std::size_t> truck_;
    viewer::VehiclePose initialTruck_{};

    std::size_t home_ = 0, team_ = 0, teamAtStart_ = 0;
    std::vector<Supply> supplies_;
    std::vector<glm::vec3> stops_; // Fixed map positions in driving order, ending at the fenced yard.
    std::set<std::string> collected_;
    bool truckHome_ = false;
    std::size_t first_ = 0, garrison_ = 0, remaining_ = 0;
    double lull_ = 0;
    std::vector<glm::vec3> search_;
};
} // namespace multiplayer
