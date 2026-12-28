#include "briefing_view.hpp"
#include "gui/ui_runtime.hpp"
#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <utility>

namespace multiplayer {
struct BriefingView::Impl : Rml::EventListener {
    std::shared_ptr<viewer::UiRuntime> runtime;
    Rml::Context* context=nullptr;
    Rml::ElementDocument* document=nullptr;
    MissionStatus status;
    std::uint32_t self=0;
    std::optional<MissionControl> control;
    bool leave=false;
    int width=960,height=600;
    explicit Impl(const std::filesystem::path& directory) : runtime(viewer::UiRuntime::acquire(directory)) {
        context=Rml::CreateContext("mission-briefing",{width,height});
        if (!context) throw std::runtime_error("Cannot create mission briefing context");
        document=context->LoadDocument((directory/"briefing.rml").string());
        if (!document) { Rml::RemoveContext("mission-briefing"); throw std::runtime_error("Cannot load mission briefing"); }
        document->AddEventListener("click",this); document->Show();
    }
    ~Impl() override { document->RemoveEventListener("click",this); Rml::RemoveContext("mission-briefing"); }
    void text(const char* id,const std::string& value) {
        auto* element=document->GetElementById(id);
        const auto encoded=Rml::StringUtilities::EncodeRml(value);
        if (element->GetInnerRML()!=encoded) element->SetInnerRML(encoded);
    }
    bool ready() const {
        for (const auto& member:status.members) if (member.id==self) return member.ready;
        return false;
    }
    void activate(const std::string& id) {
        if (id=="briefing-leave") leave=true;
        if (id=="briefing-ready" && !status.finished)
            control=MissionControl{MissionAction::Ready,status.revision,status.running || !ready()};
        if (id=="briefing-start" && !status.finished && status.coordinator==self &&
            std::all_of(status.members.begin(),status.members.end(),[](const auto& member) { return member.ready; }))
            control=MissionControl{MissionAction::Start,status.revision,false};
    }
    void ProcessEvent(Rml::Event& event) override {
        for (auto* target=event.GetTargetElement();target && target!=document;target=target->GetParentNode())
            if (target->GetId().find("briefing-")==0) { activate(target->GetId()); return; }
    }
};
BriefingView::BriefingView(const std::filesystem::path& directory) : impl_(std::make_unique<Impl>(directory)) {}
BriefingView::~BriefingView()=default;
void BriefingView::draw(const MissionStatus& status,std::uint32_t self,int width,int height) {
    auto& in=*impl_; in.status=status; in.self=self; in.width=width; in.height=height;
    in.context->SetDimensions({width,height});
    in.context->SetDensityIndependentPixelRatio(std::min(float(width)/960,float(height)/600));
    const bool debrief=status.campaign && !status.running && !status.hint.empty();
    in.document->SetClass("debriefing",debrief);
    in.document->GetElementById("failure-debriefing")->SetProperty("display",debrief?"block":"none");
    if (debrief) in.text("failure-debriefing",status.hint);
    in.text("briefing-title",status.title);
    in.text("briefing-description",status.description);
    in.text("briefing-objective",status.objective);
    in.text("briefing-notice",status.notice);
    in.text("briefing-count",std::to_string(status.members.size())+" / 8 SURVIVORS");
    in.text("briefing-kicker",status.finished?"CAMPAIGN COMPLETE":debrief?"MISSION FAILED   /   DEBRIEFING":
        status.running?"MISSION IN PROGRESS":"MISSION BRIEFING");
    std::string rows;
    for (const auto& member:status.members) rows+="<div class=\"briefing-member\"><span class=\"member-name\">"+
        Rml::StringUtilities::EncodeRml(member.name)+(member.id==self?" (you)":"")+
        (member.id==status.coordinator?" / leader":"")+"</span><span class=\"member-state\">"+
        (member.deployed?"IN MISSION":member.ready?"READY":"PREPARING")+"</span></div>";
    auto* roster=in.document->GetElementById("briefing-roster");
    if (roster->GetInnerRML()!=rows) roster->SetInnerRML(rows);
    const bool allReady=!status.members.empty() && std::all_of(status.members.begin(),status.members.end(),[](const auto& member) { return member.ready; });
    in.text("briefing-ready",status.running?"JOIN MISSION":in.ready()?"NOT READY":"READY");
    in.text("briefing-hint",status.finished?"This run is saved on the host. Leave to select or create another run.":status.running?
        "Your team is already deployed. Join when you are ready.":self==status.coordinator?
        "Wait for your friends, ready up, then start when everyone is ready.":"Ready up when prepared. Your leader starts the mission.");
    in.document->SetClass("leader",self==status.coordinator && !status.running);
    in.document->SetClass("finished",status.finished);
    auto* start=in.document->GetElementById("briefing-start");
    if (allReady && !status.finished) start->RemoveAttribute("disabled"); else start->SetAttribute("disabled",true);
    start->SetPseudoClass("disabled",!allReady || status.finished);
    in.runtime->renderer().render(*in.context,width,height);
}
void BriefingView::pointer(float x,float y) { impl_->context->ProcessMouseMove(int(x*float(impl_->width)),int(y*float(impl_->height)),0); }
void BriefingView::button(bool pressed) {
    if (pressed) impl_->context->ProcessMouseButtonDown(0,0); else impl_->context->ProcessMouseButtonUp(0,0);
}
void BriefingView::key(int code,int action) {
    using namespace Rml::Input;
    KeyIdentifier key=KI_UNKNOWN;
    if (code==GLFW_KEY_TAB) key=KI_TAB;
    if (code==GLFW_KEY_ENTER || code==GLFW_KEY_KP_ENTER) key=KI_RETURN;
    if (code==GLFW_KEY_SPACE) key=KI_SPACE;
    if (action==GLFW_PRESS && code==GLFW_KEY_R) impl_->activate("briefing-ready");
    if (code==GLFW_KEY_ENTER || code==GLFW_KEY_KP_ENTER) {
        if (action==GLFW_PRESS) {
            const auto* focus=impl_->context->GetFocusElement();
            const auto id=focus?focus->GetId():std::string{};
            impl_->activate(id=="briefing-ready" || id=="briefing-leave"?id:"briefing-start");
        }
        return;
    }
    if (action==GLFW_PRESS) impl_->context->ProcessKeyDown(key,0);
    if (action==GLFW_RELEASE) impl_->context->ProcessKeyUp(key,0);
}
std::optional<MissionControl> BriefingView::takeControl() { return std::exchange(impl_->control,{}); }
bool BriefingView::takeLeave() { return std::exchange(impl_->leave,false); }
} // namespace multiplayer
