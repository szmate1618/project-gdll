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
};
// Mission setup and objectives use authority geometry and ownership only.
class CampaignSession {
public:
    explicit CampaignSession(Scene& scene);
    void prepare(std::uint32_t mission, std::size_t players);
    glm::vec3 spawn(std::size_t slot);
    bool update(const std::vector<CampaignParticipant>& players);
    const std::vector<std::string>& buildings() const { return buildings_; }
    glm::vec3 extraction() const { return extraction_; }
    glm::vec3 target() const { return target_; }
    std::string objective() const;
private:
    std::vector<glm::vec3> indoorPoints(const viewer::HouseFloorplan& plan) const;
    glm::vec3 outdoorPoint(glm::vec2 point, float clearance = 1) const;
    void addItem(const std::string& id, const char* directory, int quantity, glm::vec3 feet,
                 std::optional<viewer::WeaponItem> weapon = {}, bool supply = false);
    Scene& scene_;
    std::mt19937 random_{std::random_device{}()};
    std::uint32_t mission_ = 0;
    std::vector<std::string> houses_, buildings_;
    std::string church_;
    std::vector<std::vector<glm::vec3>> housePoints_;
    std::vector<glm::vec3> churchPoints_;
    std::vector<glm::vec3> spawns_;
    std::vector<std::vector<glm::vec3>> startingHousePoints_;
    std::vector<std::size_t> garrison_;
    std::vector<std::string> supplyTags_;
    std::map<std::string, std::size_t> itemCounts_;
    std::set<std::string> collected_;
    std::vector<viewer::VehiclePose> vehicleStarts_;
    glm::vec3 extraction_{0}, target_{0};
    std::optional<std::size_t> truck_;
    std::size_t remaining_ = 0;
};
} // namespace multiplayer
