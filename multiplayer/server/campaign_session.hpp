#pragma once
#include "campaign.hpp"
#include <map>
#include <random>
#include <set>

namespace multiplayer {
struct CampaignParticipant {
    glm::vec3 feet;
    bool alive;
    const viewer::PlayerInventory* inventory;
    const viewer::Weapons* weapons;
    bool driving = false;
};

// One authority per named run. Placement is stable across retries, while
// deployed headcount and all event latches belong to the current attempt.
class CampaignSession {
public:
    CampaignSession(Scene& scene, const std::string& run);
    void prepare(std::uint32_t mission, std::size_t players, bool earnedDecoy);
    glm::vec3 spawn(std::size_t slot);
    bool update(const std::vector<CampaignParticipant>& players);
    bool driver(std::uint32_t vehicle, std::uint8_t seat) const;
    void describe(MissionStatus& result, glm::vec3 feet, bool onFoot) const;
    void interact(MissionAction action, glm::vec3 feet, bool onFoot,
                  viewer::PlayerInventory& inventory, viewer::Weapons& weapons);
    bool charged() const { return charged_; }
    const std::vector<std::string>& buildings() const { return buildings_; }
    glm::vec3 extraction() const { return extraction_; }
    glm::vec3 target() const { return target_; }
private:
    struct House {
        std::string name;
        glm::vec3 feet, knife;
        std::vector<glm::vec3> enemies;
        bool secondExit;
    };
    struct StagedGroup {
        const CampaignGroup* group;
        std::size_t first, end;
        bool released;
    };
    struct Supply {
        std::string tag, name;
        std::size_t rack;
    };
    enum class Decoy { None, Available, Armed, Diverted, Missed };

    std::uint32_t seed(const std::string& name) const;
    void resolveMap();
    glm::vec3 ground(glm::vec2 point, float radius = .32f) const;
    void validateRoad(const viewer::VehicleConfig& truck) const;
    void prepareTruck();
    void stageGroups(std::size_t deployed, std::size_t first);
    void release(StagedGroup& group, bool divert);
    void updateGarrison();
    void placeSupplies();
    void addItem(const std::string& id, const char* directory, int quantity, glm::vec3 feet,
                 std::optional<viewer::WeaponItem> weapon = {});
    bool atExtraction(glm::vec3 feet) const;
    std::optional<std::size_t> nearbyRack(glm::vec3 feet) const;
    std::string missing(std::optional<std::size_t> rack = {}) const;
    std::optional<MissionAction> interaction(glm::vec3 feet, bool onFoot) const;

    Scene& scene_;
    const CampaignConfig& config_;
    std::string run_;
    std::uint32_t mission_ = 0;
    std::vector<House> houses_;
    std::vector<std::string> buildings_;
    std::vector<glm::vec3> churchPoints_, entrances_, spawns_;
    std::set<std::size_t> deployed_;
    glm::vec3 extraction_{0}, cache_{0}, church_{0}, decoy_{0}, target_{0};
    std::size_t truckType_ = 0;
    std::optional<std::size_t> truck_;
    viewer::VehiclePose initialTruck_{};

    std::vector<StagedGroup> groups_;
    std::vector<std::optional<glm::vec3>> diversions_;
    std::string cue_;
    double cueTime_ = 0;
    std::size_t home_ = 0, team_ = 0;
    std::vector<Supply> supplies_;
    std::array<glm::vec3,3> racks_{};
    std::map<std::string, std::size_t> itemCounts_;
    std::set<std::string> collected_;
    bool ignited_ = false, charged_ = false, truckHome_ = false;
    double charge_ = 0;
    Decoy decoyState_ = Decoy::None;
    bool entered_ = false;
    std::size_t garrison_ = 0, remaining_ = 0; // Original garrison always owns [0,garrison_).
    double lull_ = 0;
    std::vector<glm::vec3> search_;
};
} // namespace multiplayer
