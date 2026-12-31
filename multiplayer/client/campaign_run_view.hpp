#pragma once
#include "host_setup.hpp"

namespace Rml { class Element; class ElementDocument; class Event; }
namespace multiplayer {
// Named run browser and host-owned save management for campaign setup.
class CampaignRunView {
public:
    CampaignRunView(Rml::ElementDocument& document, HostSetup& setup);
    void refreshRuns();
    void refresh();
    bool processEvent(Rml::Event& event);
    bool canStart() const;
    std::string startLabel() const;
    const CampaignSummary* latestRun() const;
    bool selectRun(const std::string& id);
    bool dialogOpen() const;
    bool dismissDialog();
private:
    enum class Dialog { None, Manage, Delete };
    Rml::Element& element(const char* id) const;
    const CampaignSummary* selectedRun() const;
    void renderRuns();
    void selectVisibleRun();
    void openDialog(Dialog dialog);
    void newRun();
    Rml::ElementDocument& document_;
    HostSetup& setup_;
    std::vector<CampaignSummary> runs_;
    std::size_t skipped_ = 0;
    std::string loadError_, dialogRun_;
    bool showArchived_ = false, loaded_ = false, choosingRun_ = false;
    Dialog dialog_ = Dialog::None;
};
} // namespace multiplayer
