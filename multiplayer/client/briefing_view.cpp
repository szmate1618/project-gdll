#include "briefing_view.hpp"
#include "character_creation.hpp"
#include "menu_view.hpp"
#include "gui/ui_runtime.hpp"
#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace multiplayer {
namespace {
using Clock=std::chrono::steady_clock;
enum class Dialog { None, Pool, Reset, Recall, Exit };
std::string color(CharacterCanvas::Color c) {
    char value[8];
    std::snprintf(value,sizeof(value),"#%02x%02x%02x",c[0],c[1],c[2]);
    return value;
}
std::string portrait(const std::string& face,CharacterCanvas::Color base,CharacterCanvas::Color ink,bool fallen=false) {
    const std::string source=fallen?"hud/dead-head":"character-faces/"+Rml::StringUtilities::EncodeRml(face);
    return "<img class='pool-face' style='background-color:"+color(base)+"; image-color:"+color(ink)+
        ";' src='../data/assets/game-icons/"+source+".png' />";
}
}
struct BriefingView::Impl : Rml::EventListener {
    std::shared_ptr<viewer::UiRuntime> runtime;
    Rml::Context* context=nullptr;
    Rml::ElementDocument* document=nullptr;
    MissionStatus status;
    std::uint32_t self=0;
    std::optional<MissionControl> control;
    bool leave=false,editing=false,focusDialog=false;
    bool reportsEnabled=false,reportRequested=false;
    int width=960,height=600;
    MenuView* menu=nullptr;
    std::function<CharacterCreation&()> characters;
    CharacterCreation* creator=nullptr;
    Dialog dialog=Dialog::None;
    std::optional<Clock::time_point> hold;
    int holdKey=0;
    std::string error,fieldNames,rosterRows,poolRows,preview;
    explicit Impl(const std::filesystem::path& directory) : runtime(viewer::UiRuntime::acquire(directory)) {
        context=Rml::CreateContext("mission-briefing",{width,height});
        if (!context) throw std::runtime_error("Cannot create mission briefing context");
        document=context->LoadDocument((directory/"briefing.rml").string());
        if (!document) { Rml::RemoveContext("mission-briefing"); throw std::runtime_error("Cannot load mission briefing"); }
        document->AddEventListener("click",this); document->Show();
    }
    ~Impl() override {
        if (creator && menu) {
            try {
                if (creator->dirty() && creator->selectedId().empty()) creator->discardChanges();
                menu->editCharacter(*creator,true);
            } catch (const std::exception&) { /* A missing local file can be selected again in the editor. */ }
        }
        document->RemoveEventListener("click",this);
        Rml::RemoveContext("mission-briefing");
    }
    Rml::Element* element(const char* id) const { return document->GetElementById(id); }
    void show(const char* id,bool visible) {
        if (visible) element(id)->RemoveProperty("display"); else element(id)->SetProperty("display","none");
    }
    void text(const char* id,const std::string& value) {
        const auto encoded=Rml::StringUtilities::EncodeRml(value);
        if (element(id)->GetInnerRML()!=encoded) element(id)->SetInnerRML(encoded);
    }
    void html(const char* id,std::string& previous,const std::string& value) {
        if (previous!=value) { element(id)->SetInnerRML(value); previous=value; }
    }
    const MissionMember* member() const {
        for (const auto& m:status.members) if (m.id==self) return &m;
        return nullptr;
    }
    bool ready() const { return member() && member()->ready; }
    bool dead() const { return member() && member()->dead; }
    bool allReady() const {
        return !status.members.empty() && std::all_of(status.members.begin(),status.members.end(),
            [](const auto& m){return m.ready && !m.deployed && !m.dead;});
    }
    bool owner() const { return status.owner && status.owner==self; }
    bool endsSession() const { return status.campaign && owner(); }
    bool join() const { return status.running && !status.victory; }
    const OperatorCondition* condition(const std::string& id) const {
        for (const auto& record:status.operators) if (record.id==id) return &record;
        return nullptr;
    }
    bool available(const std::string& id) const {
        const auto* record=condition(id);
        return !record || record->health>0;
    }
    std::string health(const std::string& id) const {
        const auto* record=condition(id);
        if (!record) return "FIT";
        if (!record->health) return "KIA";
        return record->injured ? "WOUNDED "+std::to_string(int(std::ceil(record->health*100)))+"%" : "FIT";
    }
    void open(Dialog next) {
        if (next==Dialog::Pool && !creator) creator=&characters();
        hold.reset(); error.clear(); focusDialog=true; dialog=next;
        if (dialog!=Dialog::Pool) return;
        if (ready()) control=MissionControl{MissionAction::Ready,status.revision,false};
        const auto& records=creator->library().characters();
        const CharacterRecord* first=nullptr;
        for (const auto& record:records) if (available(record.id)) {
            if (!first || record.id==status.operatorId) first=&record;
        }
        if (first) creator->selectCharacter(first->id);
        else creator->randomCharacter();
    }
    void choose(bool readyNow) {
        if (!available(creator->selectedId())) return;
        if (creator->dirty() && !creator->save()) { error=creator->status(); return; }
        creator->useCharacter();
        control=MissionControl{MissionAction::ChooseOperator,status.revision,readyNow,
                               creator->selectedId(),creator->name()};
        open(Dialog::None);
    }
    void activate(const std::string& id) try {
        if (dialog==Dialog::Pool) {
            error.clear();
            if (id=="briefing-back") { creator->discardChanges(); open(Dialog::None); }
            else if (id=="briefing-random") creator->randomCharacter();
            else if (id=="briefing-editor" && menu) {
                menu->editCharacter(*creator,true);
                editing=true;
            } else if (id=="briefing-choose" || id=="briefing-use") choose(id=="briefing-choose");
            else if (id.find("pool-id-")==0 && available(id.substr(8))) creator->selectCharacter(id.substr(8));
            return;
        }
        if (dialog!=Dialog::None) {
            if (id=="briefing-cancel") open(Dialog::None);
            else if (id=="briefing-confirm" && dialog==Dialog::Exit && endsSession()) {
                control=MissionControl{MissionAction::SaveAndExit,status.revision};
                open(Dialog::None);
            }
            else if (id=="briefing-confirm" && dialog==Dialog::Recall) {
                control=MissionControl{MissionAction::Recall,status.revision};
                open(Dialog::None);
            }
            return;
        }
        if (id=="briefing-leave") {
            if (!endsSession()) leave=true;
            else if (!status.savePending || status.running) open(Dialog::Exit);
            return;
        }
        if (id=="briefing-report" && reportsEnabled) reportRequested=true;
        if (id=="briefing-reset" && owner() && status.onHold && !status.savePending) open(Dialog::Reset);
        if (id=="briefing-recall" && owner() && status.victory) {
            if (status.recallSeconds) control=MissionControl{MissionAction::CancelRecall,status.revision};
            else open(Dialog::Recall);
        }
        if (id=="briefing-save" && status.savePending) control=MissionControl{MissionAction::RetrySave,status.revision};
        if (id=="briefing-return" && status.canReturn) control=MissionControl{MissionAction::ReturnToField,status.revision};
        if (status.finished || status.savePending) return;
        if ((id=="briefing-pool" || (id=="briefing-ready" && dead())) && characters) open(Dialog::Pool);
        else if (id=="briefing-ready" && !dead())
            control=MissionControl{MissionAction::Ready,status.revision,join() || !ready()};
        if (id=="briefing-start" && !status.running && status.coordinator==self && allReady())
            control=MissionControl{MissionAction::Start,status.revision};
    } catch (const std::exception& e) { error=e.what(); }
    void ProcessEvent(Rml::Event& event) override {
        for (auto* target=event.GetTargetElement();target && target!=document;target=target->GetParentNode()) {
            const auto& id=target->GetId();
            if (id.find("briefing-")==0 || id.find("pool-id-")==0) { activate(id); return; }
        }
    }
    void drawPool() {
        const bool random=creator->selectedId().empty();
        text("pool-label",status.race?"DRIVERS":"OPERATOR POOL");
        text("pool-title",status.race?"Choose your driver":dead()?"Deploy a replacement":"Choose your operator");
        std::string rows;
        for (const auto& r:creator->library().characters()) {
            const auto state=health(r.id);
            rows+="<button class='pool-item"+std::string(r.id==creator->selectedId()?" selected":"")+
                (state=="KIA"?" dead":state=="FIT"?"":" injured")+"' id='pool-id-"+r.id+"'"+
                (available(r.id)?"":" disabled='disabled'")+">"+portrait(r.face,r.base,r.ink,state=="KIA")+
                "<span class='pool-who'>"+Rml::StringUtilities::EncodeRml(r.name)+
                "</span><span class='pool-condition'>"+state+"</span></button>";
        }
        html("pool-list",poolRows,rows.empty()?"No saved characters yet.":rows);
        html("pool-preview",preview,portrait(creator->faces()[creator->faceIndex()].id,
             creator->color(CharacterColorTarget::Base),creator->color(CharacterColorTarget::Face)));
        text("pool-name",creator->name());
        text("pool-help",!error.empty()?error:random?"New character. Reroll or customize before saving. Only the character you use is added to your pool.":
            !available(creator->selectedId())?"This character died in this campaign. Choose another or generate a new one.":
            !status.campaign?"Select any saved character or generate a new one.":
            dead()?"Fallen operators stay out for this campaign. Recover their equipment in the field.":
            "Switching stands down your current operator. They keep their injuries and equipment.");
        text("briefing-random",random?"REROLL":"GENERATE");
        text("briefing-editor",random?"CUSTOMIZE":"CHARACTER EDITOR");
        text("briefing-use",random?"SAVE & USE":status.race?"USE DRIVER":"USE OPERATOR");
        show("briefing-choose",!join() && available(creator->selectedId()));
        show("briefing-use",available(creator->selectedId()));
    }
    void drawDialog() {
        const bool reset=dialog==Dialog::Reset;
        show("briefing-shade",dialog!=Dialog::None);
        show("pool-panel",dialog==Dialog::Pool);
        show("confirm-panel",dialog==Dialog::Recall || reset || dialog==Dialog::Exit);
        document->SetClass("reset",reset);
        if (dialog==Dialog::Pool) drawPool();
        else if (dialog==Dialog::Exit) {
            text("confirm-label","CAMPAIGN OWNER   /   END SESSION");
            text("confirm-title",status.running?"Save and exit for everyone?":"Exit for everyone?");
            text("confirm-detail","All players will be disconnected.");
            text("confirm-copy",join()?"Resume later from the saved positions, including vehicle seats.":
                status.victory?"The team keeps its victory and all progress since then.":"Your saved campaign will remain available.");
            text("briefing-confirm",status.running?"SAVE & EXIT FOR EVERYONE":"EXIT FOR EVERYONE");
            show("hold-track",false);
        } else if (dialog!=Dialog::None) {
            text("confirm-label",reset?"CAMPAIGN OWNER   /   RESET MISSION":"CAMPAIGN OWNER   /   RECALL");
            text("confirm-title",reset?"Reset "+status.missionName+" for everyone?":"Recall everyone to briefing?");
            text("confirm-detail",reset?status.progress:fieldNames);
            text("confirm-copy",reset?"Restore the world, equipment and operators to the start of this mission. Injuries and deaths from this attempt are undone. Earlier victories stay saved.":
                "Players in the field get 60 seconds to wrap up or accept victory early. Everything they do still counts. You can cancel during the countdown.");
            text("briefing-confirm",reset?"HOLD TO RESET  ·  2s":"START RECALL");
            show("hold-track",reset);
            const double elapsed=hold?std::chrono::duration<double>(Clock::now()-*hold).count():0.;
            element("hold-progress")->SetProperty("width",std::to_string(std::min(100.,elapsed*50))+"%");
            if (reset && elapsed>=2) {
                control=MissionControl{MissionAction::Reset,status.revision};
                open(Dialog::None);
            }
        }
        if (focusDialog) {
            context->Update();
            if (dialog==Dialog::None) { if (auto* current=context->GetFocusElement()) current->Blur(); }
            else element(dialog==Dialog::Pool?"briefing-back":"briefing-cancel")->Focus();
            focusDialog=false;
        }
    }
    void drawBriefing() {
        const bool debrief=status.onHold && !status.hint.empty();
        document->SetClass("debriefing",debrief);
        show("failure-debriefing",debrief);
        if (debrief) text("failure-debriefing",status.hint);
        text("briefing-title",status.title);
        text("briefing-description",status.description);
        text("briefing-objective",status.onHold?status.progress:status.objective);
        text("briefing-notice",!error.empty()?error:status.notice);
        text("briefing-count",std::to_string(status.members.size())+(status.race?" / 8 DRIVERS":" / 8 SURVIVORS"));
        text("briefing-kicker",status.finished?"CAMPAIGN COMPLETE":status.paused?"MISSION PAUSED":
            debrief?"MISSION ON HOLD   /   DEBRIEFING":status.onHold?"MISSION ON HOLD":
            status.victory?"VICTORY SECURED   /   NEXT MISSION":status.running?"MISSION IN PROGRESS":"MISSION BRIEFING");
        std::string rows;
        int count=0; fieldNames.clear();
        for (const auto& m:status.members) {
            if (m.deployed) { if (count++) fieldNames+=", "; fieldNames+=m.name; }
            rows+="<div class='briefing-member "+std::string(m.deployed?"field":m.ready?"ready":"")+
                "'><span class='member-name'>"+Rml::StringUtilities::EncodeRml(m.name)+(m.id==self?" (you)":"")+
                (m.id==status.owner?" / host":m.id==status.coordinator?" / leader":"")+"</span><span class='member-state'>"+
                (m.deployed?"IN FIELD":m.dead?"<img class='kia-face' src='../data/assets/game-icons/hud/dead-head.png' /> KIA":
                 m.ready?"READY":"PREPARING")+"</span></div>";
        }
        html("briefing-roster",rosterRows,rows);
        show("operator-strip",characters && !status.finished);
        text("operator-label",status.race?"YOUR DRIVER":"YOUR OPERATOR");
        if (member()) text("operator-name",member()->name+"   /   "+health(status.operatorId));
        text("briefing-pool",status.race?"SWITCH DRIVER":dead()?"CHOOSE REPLACEMENT":status.campaign?"STAND DOWN / SWITCH":"SWITCH CHARACTER");
        show("field-strip",status.victory);
        show("briefing-recall",owner() && status.victory);
        text("field-title",status.recallSeconds?"Returning to briefing in "+std::to_string(status.recallSeconds)+"s":
            std::to_string(count)+" still in "+status.missionName);
        text("field-names",fieldNames);
        text("briefing-recall",status.recallSeconds?"CANCEL RECALL":"RECALL TO BRIEFING...");
        show("briefing-reset",owner() && status.onHold && !status.savePending);
        show("briefing-report", reportsEnabled);
        show("briefing-return",status.canReturn);
        show("briefing-save",status.savePending && !status.running);
        show("briefing-leave",!endsSession() || !status.savePending || status.running);
        text("briefing-leave",!endsSession()?"LEAVE SESSION":status.running?"SAVE & EXIT FOR EVERYONE":"EXIT FOR EVERYONE");
        text("briefing-ready",dead()?"CHOOSE OPERATOR":join()?(status.rejoining?"REJOIN MISSION":"JOIN MISSION"):ready()?"NOT READY":"READY");
        text("briefing-start",status.paused?"RESUME MISSION":status.onHold?"RETRY MISSION":"START MISSION");
        text("briefing-hint",status.finished?"This run is saved on the host. Leave to select or create another run.":
            dead()?"Choose another operator or generate a replacement. Your equipment is still in the field.":
            status.paused?"Resume at your saved positions. New operators deploy at the mission start.":
            status.onHold?"Retry from the mission start. The world, injuries and equipment stay as you left them.":
            status.victory?"Prepare for the next mission while the team finishes in the field.":
            join()?"Your team is deployed. Join when you are ready.":self==status.coordinator?
            "Ready up, then start when everyone is ready.":"Ready up when prepared. Your leader starts the mission.");
        document->SetClass("leader",self==status.coordinator && !status.running);
        document->SetClass("finished",status.finished || status.savePending);
        auto* start=element("briefing-start");
        if (allReady() && !status.finished) start->RemoveAttribute("disabled"); else start->SetAttribute("disabled",true);
        start->SetPseudoClass("disabled",!allReady() || status.finished);
        drawDialog();
    }
};
BriefingView::BriefingView(const std::filesystem::path& directory) : impl_(std::make_unique<Impl>(directory)) {}
BriefingView::~BriefingView()=default;
void BriefingView::setEditor(MenuView* menu, std::function<CharacterCreation&()> characters) {
    impl_->menu=menu;
    impl_->characters=std::move(characters);
    impl_->creator=nullptr;
}
bool BriefingView::editing() const { return impl_->editing; }
void BriefingView::draw(const MissionStatus& status,std::uint32_t self,int width,int height) {
    auto& in=*impl_;
    if ((in.dialog==Dialog::Reset || in.dialog==Dialog::Recall || in.dialog==Dialog::Exit) &&
        (status.revision!=in.status.revision || status.owner!=self)) in.open(Dialog::None);
    in.status=status; in.self=self; in.width=width; in.height=height;
    if (in.editing) {
        in.menu->draw(MenuScreen::Character,"",in.creator->faceName(),width,height);
        if (in.menu->takeCommand()==MenuCommand::Back) {
            in.editing=false;
            in.creator->releasePointer();
            if (!in.creator->hasCharacter()) in.creator->randomCharacter();
        }
        return;
    }
    in.context->SetDimensions({width,height});
    in.context->SetDensityIndependentPixelRatio(std::min(float(width)/960,float(height)/600));
    in.drawBriefing();
    in.runtime->renderer().render(*in.context,width,height);
}
void BriefingView::pointer(float x,float y) {
    auto& in=*impl_;
    if (in.editing) { in.menu->pointer(x,y); return; }
    in.context->ProcessMouseMove(int(x*in.width),int(y*in.height),0);
    if (!in.holdKey && in.context->GetHoverElement()!=in.element("briefing-confirm")) in.hold.reset();
}
void BriefingView::button(bool pressed,int button,int modifiers) {
    auto& in=*impl_;
    if (in.editing) { in.menu->button(button,pressed,modifiers); return; }
    if (button) return;
    if (pressed) {
        in.context->ProcessMouseButtonDown(0,0);
        if (in.dialog==Dialog::Reset && in.context->GetHoverElement()==in.element("briefing-confirm")) {
            in.holdKey=0; in.hold=Clock::now();
        }
    } else {
        in.hold.reset();
        in.context->ProcessMouseButtonUp(0,0);
    }
}
void BriefingView::key(int code,int action,int modifiers) {
    auto& in=*impl_;
    if (in.editing) { in.menu->key(code,action,modifiers); return; }
    if (action==GLFW_RELEASE && in.holdKey==code) in.hold.reset();
    if (action!=GLFW_PRESS) return;
    if (code==GLFW_KEY_ESCAPE) {
        in.activate(in.dialog==Dialog::Pool?"briefing-back":"briefing-cancel");
    } else if (code==GLFW_KEY_TAB) {
        in.hold.reset();
        in.context->ProcessKeyDown(Rml::Input::KI_TAB,modifiers&GLFW_MOD_SHIFT?Rml::Input::KM_SHIFT:0);
        in.context->ProcessKeyUp(Rml::Input::KI_TAB,0);
    } else if (code==GLFW_KEY_R && in.dialog==Dialog::None) in.activate("briefing-ready");
    else if (code==GLFW_KEY_ENTER || code==GLFW_KEY_KP_ENTER || code==GLFW_KEY_SPACE) {
        const auto* focus=in.context->GetFocusElement();
        const auto id=focus && focus->GetTagName()=="button" ? focus->GetId() : "briefing-start";
        if (in.dialog==Dialog::Reset && id=="briefing-confirm") { in.hold=Clock::now(); in.holdKey=code; }
        else in.activate(id);
    }
}
void BriefingView::character(unsigned codepoint) { if (editing()) impl_->menu->character(codepoint); }
void BriefingView::wheel(float amount) {
    if (editing()) impl_->menu->wheel(amount);
    else impl_->context->ProcessMouseWheel(-amount,0);
}
void BriefingView::focusLost() { impl_->hold.reset(); if (editing()) impl_->menu->focusLost(); }
std::optional<MissionControl> BriefingView::takeControl() { return std::exchange(impl_->control,{}); }
bool BriefingView::takeLeave() { return std::exchange(impl_->leave,false); }
void BriefingView::enableReports(bool enabled) { impl_->reportsEnabled=enabled; }
bool BriefingView::takeReport() { return std::exchange(impl_->reportRequested,false); }
} // namespace multiplayer
