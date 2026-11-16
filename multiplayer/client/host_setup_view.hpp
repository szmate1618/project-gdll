#pragma once
#include "host_setup.hpp"
#include <RmlUi/Core/EventListener.h>

namespace Rml { class ElementDocument; class Element; class Event; }
namespace multiplayer {
// Local RmlUi controls for the shared offline/hosting draft; no session lifecycle.
class HostSetupView final : public Rml::EventListener {
public:
    HostSetupView(Rml::ElementDocument& document, const Options& defaults,
                  const std::vector<std::filesystem::path>& scenarioDirectories);
    ~HostSetupView() override;
    void ProcessEvent(Rml::Event& event) override;
    ServerOptions options(bool singlePlayer = false);
    bool canStart() const;
    void refreshCampaignProgress();
private:
    Rml::Element& element(const char* id) const;
    void selectCategory(HostScenarioCategory category);
    void refreshRace(const HostScenario& scenario);
    void refresh();
    void syncOptions();
    void refreshCampaignRuns();
    void refreshCampaign();
    Rml::ElementDocument& document_;
    HostSetup setup_;
    HostScenarioCategory category_ = HostScenarioCategory::Test;
    std::array<std::size_t, hostScenarioCategories.size()> categorySelections_{};
    std::vector<CampaignRun> campaignRuns_;
};
} // namespace multiplayer
