#pragma once
#include "zombie_scenario_config.hpp"
#include <glm/vec2.hpp>

namespace multiplayer {
inline constexpr std::uint32_t campaignMissionCount = 3;
using CampaignBounds = viewer::ZombieHordeConfig::Rectangle;

struct CampaignMission {
    std::string id, title, briefing, debriefing, failureDebriefing;
    viewer::ZombieScenarioConfig zombies;
    bool rebuildWorld = false;
    std::size_t firstActor = 0, actorSlots = 0;
};
struct CampaignSupplyStop {
    std::string label;
    std::array<glm::vec2,2> crates;
};
// Absolute runtime X/Z metres. The authority resolves height and validates the
// authored road, building and spawn regions against the loaded level.
struct CampaignConfig {
    std::string title, level, church, checkpointLabel, cacheLabel, churchLabel, vehicle;
    std::size_t slots;
    glm::vec2 extraction, checkpoint, supplyStart, cache;
    std::vector<CampaignSupplyStop> supplyStops; // In driving order after the truck.
    bool optionalSupplies = false;
    std::vector<glm::vec2> road; // Includes both endpoints, cache first.
    std::vector<glm::vec2> basilicaRoad; // Reversed part of road, starting at HQ.
    float radius, height, safeDistance;
    std::array<CampaignMission, campaignMissionCount> missions;
    CampaignBounds houses;
    std::string equippedItem, houseItem;
    std::vector<std::string> sprayCans; // One ground item per listed deployment slot.
    bool neighborWeapons = false;
    float separation, enemyDistance, searchDelay;
    std::size_t housePoolSize = 0; // Older definitions use every eligible house.
    std::size_t perHouse, searchThreshold;
    std::size_t garrisonSolo;
    viewer::ZombieGroupScaling garrison;

    // Unique files in mission/group order, independent of the installation path.
    std::vector<std::filesystem::path> densityImages() const;
};
std::filesystem::path campaignConfigPath();
CampaignConfig loadCampaignConfig(const std::filesystem::path& path);
const CampaignConfig& campaignConfig();
}
