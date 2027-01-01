#pragma once
#include "scene.hpp"
#include "campaign_config.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace multiplayer {
struct CampaignSummary {
    std::string id, name;
    std::uint32_t completed = 0;
    std::int64_t lastPlayed = 0; // Unix milliseconds; zero until the first launch.
    bool archived = false;
    bool singlePlayer = false; // Latest launch mode, used by the main-menu shortcut.
};
struct CampaignRun : CampaignSummary {
    std::vector<std::uint8_t> checkpoint{}, baseline{}; // Host-only state and pre-mission rollback point.
    std::uint64_t lastItemId = 0; // Run-wide, never rewound by a mission reset.
};
// Host-owned saves. A run is independent of character selection and other runs.
class CampaignSaves {
public:
    explicit CampaignSaves(std::filesystem::path directory);
    std::vector<CampaignSummary> list(std::size_t* skipped = nullptr) const;
    CampaignRun create(const std::string& name) const;
    CampaignRun read(const std::string& id) const;
    CampaignRun rename(const std::string& id, const std::string& name) const;
    CampaignRun setArchived(const std::string& id, bool archived) const;
    void remove(const std::string& id) const;
    CampaignRun played(const std::string& id, bool singlePlayer) const;
    CampaignRun complete(const std::string& id, std::uint32_t mission) const;
    void recordItems(CampaignRun& previous, std::uint64_t lastItemId) const;
    CampaignRun checkpoint(const CampaignRun& previous, std::vector<std::uint8_t> state,
                           std::vector<std::uint8_t> baseline, bool advance,
                           std::optional<std::uint64_t> lastItemId = {}) const;
private:
    CampaignRun current(const CampaignRun& previous) const;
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
