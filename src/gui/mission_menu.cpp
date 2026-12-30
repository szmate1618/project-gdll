#include "mission_menu.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <utility>

namespace viewer {
namespace {
constexpr const char* buttons[] = {"mission-resume", "mission-abandon", "mission-save-exit",
                                  "mission-report", "mission-cancel", "mission-confirm"};
}
void MissionMenu::configure(MissionMenuMode mode,const std::string& name,const std::string& notice,
                            const std::string& debriefing, bool reports, bool canSaveAndExit) {
    const bool enabled = reports && mode != MissionMenuMode::Death;
    const bool host=canSaveAndExit && (mode==MissionMenuMode::Campaign || mode==MissionMenuMode::Victory);
    if (reports_!=enabled || mode_!=mode || canSaveAndExit_!=host) {
        reports_=enabled; mode_=mode; canSaveAndExit_=host;
        open();
    }
    document_.SetClass("reports", reports_);
    document_.SetClass("campaign-host",host);
    const auto text=[&](const char* id,const std::string& label) {
        auto* element=document_.GetElementById(id);
        const auto value=Rml::StringUtilities::EncodeRml(label);
        if (element->GetInnerRML()!=value) element->SetInnerRML(value);
    };
    const bool victory=mode==MissionMenuMode::Victory, death=mode==MissionMenuMode::Death;
    const bool campaign=mode!=MissionMenuMode::Standard;
    document_.SetClass("campaign",campaign);
    document_.SetClass("victory",victory);
    document_.SetClass("debriefing",(victory || death) && !debriefing.empty());
    document_.SetClass("death",death);
    text("mission-name",name);
    text("mission-title",victory?"MISSION COMPLETE":death?"OPERATOR LOST":"MISSION MENU");
    text("mission-debriefing",victory || death ? debriefing : "");
    text("mission-copy",notice);
    text("mission-resume",victory?"KEEP PLAYING":death?"RETURN TO BRIEFING":"RESUME");
    text("mission-abandon",victory?"ACCEPT VICTORY":campaign?"RETREAT TO BRIEFING":"ABANDON MISSION");
    text("mission-question",host?"Save and exit for everyone?":"Abandon this mission?");
    text("mission-description",host ?
        (victory?"Your victory will be saved. All players will be disconnected.":
                 "All players will be disconnected. Resume later from your saved positions.") :
        "This attempt's progress will be discarded.");
    text("mission-confirm",host?"SAVE & EXIT FOR EVERYONE":"CONFIRM ABANDON");
    text("mission-footer",victory?"ESC  ·  KEEP PLAYING":death?"ENTER  ·  CONTINUE":"ESC  ·  BACK");
}
void MissionMenu::open() {
    confirming_ = false; selected_ = 0; action_.reset(); pressed_.clear();
    document_.SetClass("confirming", false); updateFocus();
}
const char* MissionMenu::selectedButton() const {
    if (confirming_) return selected_ ? "mission-confirm" : "mission-cancel";
    if (selected_==0) return "mission-resume";
    if (selected_==1) return "mission-abandon";
    return selected_==2 && canSaveAndExit_ ? "mission-save-exit" : "mission-report";
}
void MissionMenu::updateFocus() {
    const std::string chosen=selectedButton();
    for (const auto* id : buttons)
        document_.GetElementById(id)->SetPseudoClass("focus", id==chosen);
}
void MissionMenu::activate(const std::string& id) {
    if (id == "mission-resume") action_ = MissionMenuAction::Resume;
    else if (id == "mission-report" && reports_) action_ = MissionMenuAction::Report;
    else if (id=="mission-abandon" && mode_!=MissionMenuMode::Standard) action_=MissionMenuAction::Abandon;
    else if (id=="mission-confirm" && confirming_)
        action_=canSaveAndExit_ ? MissionMenuAction::SaveAndExit : MissionMenuAction::Abandon;
    else {
        confirming_ = id=="mission-abandon" || (id=="mission-save-exit" && canSaveAndExit_);
        selected_ = 0;
        document_.SetClass("confirming", confirming_); updateFocus();
    }
}
void MissionMenu::key(MissionMenuKey key) {
    if (key == MissionMenuKey::Activate) activate(selectedButton());
    else if (mode_!=MissionMenuMode::Death) {
        const int count = confirming_ ? 2 : 2 + int(canSaveAndExit_) + int(reports_);
        selected_ = (selected_ + (key == MissionMenuKey::Previous ? count - 1 : 1)) % count;
        updateFocus();
    }
}
bool MissionMenu::cancelConfirmation() {
    if (!confirming_) return false;
    open(); return true;
}
std::optional<MissionMenuAction> MissionMenu::takeAction() { return std::exchange(action_, {}); }
void MissionMenu::process(const std::vector<HudPointerEvent>& events, int width, int height,
                          const PresentationViewport& presentation) {
    const auto hit = [&](const char* id) {
        auto* element = document_.GetElementById(id);
        if (!element || !element->IsVisible(true)) return false;
        const auto p = presentation.scenePointer(pointer_.x, pointer_.y, width, height);
        const auto low = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
        return p.x >= low.x && p.y >= low.y && p.x <= low.x + size.x && p.y <= low.y + size.y;
    };
    for (const auto& event : events) {
        if (event.action == HudPointerAction::Move) pointer_ = {event.x, event.y};
        if (event.action == HudPointerAction::Cancel) pressed_.clear();
        if (event.action == HudPointerAction::Press) {
            pressed_.clear();
            for (const auto* id : buttons)
                if (hit(id)) { pressed_ = id; break; }
        }
        if (event.action != HudPointerAction::Release) continue;
        if (!pressed_.empty() && hit(pressed_.c_str())) {
            activate(pressed_);
        }
        pressed_.clear();
    }
    for (const auto* id : buttons)
        document_.GetElementById(id)->SetPseudoClass("hover", hit(id));
}
}
