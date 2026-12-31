#pragma once
#include "host_setup.hpp"
#include <RmlUi/Core/EventListener.h>
#include <memory>

namespace Rml { class ElementDocument; class Element; class Event; }
namespace multiplayer {
class CampaignRunView;
// Local RmlUi controls for the shared offline/hosting draft; no session lifecycle.
class HostSetupView final : public Rml::EventListener {
public:
    HostSetupView(Rml::ElementDocument& document, const Options& defaults,
                  const std::vector<std::filesystem::path>& scenarioDirectories,
                  const std::filesystem::path& campaignDirectory = {});
    ~HostSetupView() override;
    void ProcessEvent(Rml::Event& event) override;
    ServerOptions options(bool singlePlayer = false);
    bool canStart() const;
    std::filesystem::path preloadMap() const { return setup_.preloadMap(); }
    void refreshCampaignProgress();
    bool selectCampaignRun(const std::string& id);
    const CampaignSummary* latestCampaignRun() const;
    std::string startLabel(bool singlePlayer) const;
    bool campaignDialogOpen() const;
    bool dismissCampaignDialog();
private:
    Rml::Element& element(const char* id) const;
    void selectCategory(HostScenarioCategory category);
    void refreshRace(const HostScenario& scenario);
    void refresh();
    void syncOptions();
    Rml::ElementDocument& document_;
    HostSetup setup_;
    HostScenarioCategory category_ = HostScenarioCategory::Test;
    std::array<std::size_t, hostScenarioCategories.size()> categorySelections_{};
    std::unique_ptr<CampaignRunView> campaign_;
};
} // namespace multiplayer
