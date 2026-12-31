#include "campaign_run_view.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <algorithm>
#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace multiplayer {
namespace {
void text(Rml::Element& element, const std::string& value) {
    element.SetInnerRML(Rml::StringUtilities::EncodeRml(value));
}
std::string lastPlayed(const CampaignSummary& run) {
    if (!run.lastPlayed) return "Not played yet";
    const auto timestamp = static_cast<std::time_t>(run.lastPlayed / 1000);
    const auto* local = std::localtime(&timestamp);
    if (!local) return "Last played: unknown date";
    std::ostringstream result;
    result.imbue(std::locale::classic());
    result << "Last played " << std::put_time(local, "%d %b %Y, %H:%M");
    return result.str();
}
}
CampaignRunView::CampaignRunView(Rml::ElementDocument& document, HostSetup& setup)
    : document_(document), setup_(setup) { refreshRuns(); }
Rml::Element& CampaignRunView::element(const char* id) const {
    auto* result = document_.GetElementById(id);
    if (!result) throw std::runtime_error(std::string("Missing campaign element: ") + id);
    return *result;
}
const CampaignSummary* CampaignRunView::selectedRun() const {
    if (choosingRun_) return nullptr;
    const auto found = std::find_if(runs_.begin(), runs_.end(), [&](const auto& run) { return run.id == setup_.campaignRun; });
    return found == runs_.end() ? nullptr : &*found;
}
const CampaignSummary* CampaignRunView::latestRun() const {
    const auto found = std::find_if(runs_.begin(), runs_.end(), [](const auto& run) {
        return run.lastPlayed > 0 && !run.archived && run.completed < campaignMissionCount;
    });
    return found == runs_.end() ? nullptr : &*found;
}
void CampaignRunView::refreshRuns() {
    try {
        (void)campaignConfig(); // Keep an invalid installation local to the campaign screen.
        runs_ = CampaignSaves(setup_.campaignDirectory).list(&skipped_);
        loadError_.clear();
        if (!loaded_ && setup_.campaignRun.empty()) {
            if (const auto* run = latestRun()) setup_.campaignRun = run->id;
        }
    } catch (const std::exception& error) { runs_.clear(); loadError_ = error.what(); }
    loaded_ = true;
    renderRuns();
}
void CampaignRunView::renderRuns() {
    std::string rows;
    for (const auto& run : runs_) {
        if (run.archived != showArchived_) continue;
        const auto status = run.completed == campaignMissionCount ? "Completed" :
            std::to_string(run.completed) + "/3 completed / Next: " + campaignMissionTitle(run.completed);
        rows += "<button class=\"campaign-run-row" + std::string(run.id == setup_.campaignRun ? " selected" : "") +
            "\" data-run=\"" + run.id + "\"><span class=\"campaign-run-name\">" +
            Rml::StringUtilities::EncodeRml(run.name) + "</span><span>" + Rml::StringUtilities::EncodeRml(status) +
            "</span><span>" + Rml::StringUtilities::EncodeRml(lastPlayed(run)) + "</span></button>";
    }
    const bool empty = rows.empty();
    element("campaign-run-list").SetInnerRML(rows);
    element("campaign-runs-panel").SetClass("empty-runs", empty);
    text(element("campaign-empty"), !loadError_.empty() ? "Runs could not be loaded. See the details." :
        showArchived_ ? "No archived runs." : "No active runs. Choose New run to begin.");
    text(element("campaign-show-archived"), showArchived_ ? "SHOW ACTIVE RUNS" : "SHOW ARCHIVED RUNS");
    element("campaign-show-archived").SetClass("active", showArchived_);
}
void CampaignRunView::selectVisibleRun() {
    choosingRun_ = false;
    if (const auto* run = selectedRun(); run && run->archived == showArchived_) return;
    for (const auto& run : runs_) if (run.archived == showArchived_) { setup_.campaignRun = run.id; return; }
    choosingRun_ = true;
}
void CampaignRunView::refresh() {
    const auto* run = selectedRun();
    const bool creating = setup_.campaignRun.empty() && !choosingRun_;
    element("host-screen").SetClass("new-campaign-run", creating);
    element("host-screen").SetClass("campaign-run-unavailable", !creating && !run);
    text(element("campaign-selected-name"), run ? run->name : choosingRun_ ? "Choose a run" : "Run unavailable");
    text(element("campaign-progress"), run ? std::to_string(run->completed) + " / 3 MISSIONS COMPLETED" +
        (run->archived ? " / ARCHIVED" : "") : "Choose another run, or create a new one.");
    text(element("campaign-last-played"), run ? lastPlayed(*run) + (run->lastPlayed ? (run->singlePlayer ? " / Single player" : " / Host game") : "") : "");
    const auto completed = run ? run->completed : 0;
    text(element("campaign-next"), loadError_.empty() ? campaignMissionTitle(completed) : "Campaign unavailable");
    text(element("campaign-brief"), loadError_.empty() ? campaignMissionBriefing(completed) : "");
    text(element("campaign-checkpoint"), run && run->archived ? "Restore this run in Manage to continue playing." :
        completed == campaignMissionCount ? "This run is complete. Start a new run to play again." :
        "Resume from your last save or reset the mission to its starting state.");
    element("campaign-manage").SetProperty("display", run && !creating ? "block" : "none");
    auto& name = dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name"));
    if (name.GetValue() != setup_.campaignName) name.SetValue(setup_.campaignName);
    const auto& scenario = setup_.scenarios().at(setup_.selected);
    const auto warning=skipped_ ? "Skipped incompatible or unreadable saves ("+std::to_string(skipped_)+"). Files kept." : "";
    text(element("campaign-error"), !loadError_.empty() ? loadError_ : !scenario.error.empty() ? scenario.error : warning);
    auto& list = element("campaign-run-list");
    for (int i = 0; i < list.GetNumChildren(); ++i) {
        auto& row = *list.GetChild(i);
        row.SetClass("selected", row.GetAttribute<Rml::String>("data-run", "") == setup_.campaignRun);
    }
}
bool CampaignRunView::canStart() const {
    if (dialogOpen() || !loadError_.empty() || choosingRun_) return false;
    if (setup_.campaignRun.empty()) return !setup_.campaignName.empty();
    const auto* run = selectedRun();
    return run && !run->archived && run->completed < campaignMissionCount;
}
std::string CampaignRunView::startLabel() const {
    if (choosingRun_) return "CHOOSE A RUN";
    if (setup_.campaignRun.empty()) return "START NEW RUN";
    const auto* run = selectedRun();
    if (!run) return "RUN UNAVAILABLE";
    if (run->archived) return "RUN ARCHIVED";
    if (run->completed == campaignMissionCount) return "RUN COMPLETED";
    return "CONTINUE RUN / MISSION " + std::to_string(run->completed + 1);
}
bool CampaignRunView::selectRun(const std::string& id) {
    const auto found = std::find_if(runs_.begin(), runs_.end(), [&](const auto& run) {
        return run.id == id && !run.archived && run.completed < campaignMissionCount;
    });
    if (found == runs_.end()) return false;
    setup_.campaignRun = id;
    showArchived_ = false;
    choosingRun_ = false;
    renderRuns();
    refresh();
    return true;
}
void CampaignRunView::newRun() {
    setup_.campaignRun.clear();
    setup_.campaignName = "New run";
    showArchived_ = false;
    choosingRun_ = false;
    renderRuns(); refresh();
    auto& name = dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name"));
    name.Focus(); name.SetSelectionRange(0, int(name.GetValue().size()));
}
bool CampaignRunView::dialogOpen() const { return dialog_ != Dialog::None; }
bool CampaignRunView::dismissDialog() {
    if (!dialogOpen()) return false;
    dialog_ = Dialog::None;
    element("host-screen").SetClass("campaign-dialog-open", false);
    element("campaign-manage").Focus();
    return true;
}
void CampaignRunView::openDialog(Dialog dialog) {
    const auto* run = selectedRun();
    if (!run) return;
    dialogRun_ = run->id;
    dialog_ = dialog;
    const bool deleting = dialog == Dialog::Delete;
    element("host-screen").SetClass("campaign-dialog-open", true);
    element("campaign-dialog").SetClass("confirm-delete", deleting);
    text(element("campaign-dialog-title"), deleting ? "DELETE RUN?" : "MANAGE RUN");
    text(element("campaign-dialog-message"), deleting ? "Delete \"" + run->name + "\" and its saved progress? This cannot be undone." :
        run->name + " / " + std::to_string(run->completed) + " of 3 missions completed");
    text(element("campaign-archive"), run->archived ? "RESTORE RUN" : "ARCHIVE RUN");
    text(element("campaign-dialog-error"), "");
    auto& name = dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-rename"));
    name.SetValue(run->name);
    if (deleting) element("campaign-dialog-cancel").Focus();
    else { name.Focus(); name.SetSelectionRange(0, int(name.GetValue().size())); }
}
bool CampaignRunView::processEvent(Rml::Event& event) {
    if (event.GetId() == Rml::EventId::Change) {
        if (event.GetTargetElement()->GetId() != "campaign-name") return false;
        setup_.campaignName = dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name")).GetValue();
        return true;
    }
    if (event.GetId() != Rml::EventId::Click) return false;
    for (auto* target = event.GetTargetElement(); target && target != &document_; target = target->GetParentNode()) {
        const auto& id = target->GetId();
        if (dialogOpen()) {
            try {
                CampaignSaves saves(setup_.campaignDirectory);
                if (id == "campaign-dialog-cancel") { dismissDialog(); return true; }
                if (id == "campaign-delete" && dialog_ == Dialog::Manage) { openDialog(Dialog::Delete); return true; }
                if (id == "campaign-rename-save" && dialog_ == Dialog::Manage) {
                    saves.rename(dialogRun_, dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-rename")).GetValue());
                } else if (id == "campaign-archive" && dialog_ == Dialog::Manage) {
                    const auto* run = selectedRun();
                    if (!run || run->id != dialogRun_) throw std::runtime_error("Select the campaign again");
                    saves.setArchived(dialogRun_, !run->archived);
                    showArchived_ = false;
                } else if (id == "campaign-delete-confirm" && dialog_ == Dialog::Delete) {
                    saves.remove(dialogRun_);
                    setup_.campaignRun.clear();
                    // Deliberate deletion chooses another visible run, or the new-run form when empty.
                    refreshRuns();
                    for (const auto& run : runs_) if (run.archived == showArchived_) { setup_.campaignRun = run.id; break; }
                } else continue;
                dismissDialog(); refreshRuns(); selectVisibleRun(); renderRuns(); refresh();
                if (!selectedRun()) element("campaign-new").Focus();
                else element("campaign-manage").Focus();
                return true;
            } catch (const std::exception& error) { text(element("campaign-dialog-error"), error.what()); return true; }
        } else {
            if (id == "campaign-new") { newRun(); return true; }
            if (id == "campaign-show-archived") { showArchived_ = !showArchived_; selectVisibleRun(); renderRuns(); return true; }
            if (id == "campaign-manage") { openDialog(Dialog::Manage); return true; }
            if (target->HasAttribute("data-run")) {
                setup_.campaignRun = target->GetAttribute<Rml::String>("data-run", "");
                choosingRun_ = false; refresh(); return true;
            }
        }
    }
    // Block background setup controls while the management dialog is open.
    return dialogOpen();
}
} // namespace multiplayer
