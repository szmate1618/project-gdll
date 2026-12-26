#pragma once
#include "zombie_scenario_config.hpp"
#include <glm/vec2.hpp>

namespace multiplayer {
inline constexpr std::uint32_t campaignMissionCount = 3;
using CampaignBounds = viewer::ZombieHordeConfig::Rectangle;

struct CampaignCount {
    std::size_t solo, extra, cap;
    std::size_t forTeam(std::size_t deployed) const;
};
enum class CampaignEvent { Deploy, Approach, Ignition, Reserve };
struct CampaignGroup {
    viewer::ZombieHordeConfig horde;
    CampaignCount count;
    CampaignEvent event;
    glm::vec2 center{};
    float radius = 0;
    std::optional<CampaignBounds> diversion;
    std::string cue;
};
struct CampaignMission {
    std::string id, title, briefing;
    std::vector<CampaignGroup> groups;
};
// Absolute runtime X/Z metres. The authority resolves height and validates the
// authored road, building and spawn regions against the loaded level.
struct CampaignConfig {
    std::string title, level, church, checkpointLabel, cacheLabel, churchLabel, vehicle;
    std::size_t slots;
    glm::vec2 checkpoint, cache, decoy;
    std::vector<glm::vec2> road; // Includes both endpoints, cache first.
    float radius, height, safeDistance;
    std::array<CampaignMission, campaignMissionCount> missions;
    CampaignBounds houses;
    float separation, enemyDistance, chargeSeconds, searchDelay;
    std::size_t perHouse, searchThreshold;
    CampaignCount garrison;
};
std::filesystem::path campaignConfigPath();
CampaignConfig loadCampaignConfig(const std::filesystem::path& path);
const CampaignConfig& campaignConfig();
}
