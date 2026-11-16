#pragma once
#include "scene.hpp"

namespace multiplayer {
inline constexpr std::uint32_t campaignMissionCount = 3;
struct CampaignRun {
    std::string id, name;
    std::uint32_t completed = 0;
};
// Host-owned saves. A run is independent of character selection and other runs.
class CampaignSaves {
public:
    explicit CampaignSaves(std::filesystem::path directory);
    std::vector<CampaignRun> list() const;
    CampaignRun create(const std::string& name) const;
    CampaignRun read(const std::string& id) const;
    CampaignRun complete(const std::string& id, std::uint32_t mission) const;
private:
    void write(const CampaignRun& run) const;
    std::filesystem::path path(const std::string& id) const;
    std::filesystem::path directory_;
};
std::filesystem::path campaignSaveDirectory();
std::string campaignMissionTitle(std::uint32_t mission);
std::string campaignMissionBriefing(std::uint32_t mission);
void configureCampaign(Options& options);
viewer::PlayerInventory campaignInventory(const std::filesystem::path& root);
viewer::Weapons campaignWeapons(const std::filesystem::path& root);
} // namespace multiplayer
