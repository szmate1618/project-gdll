#include "menu_view.hpp"
#include "menu_rain.hpp"
#include "menu_video.hpp"
#include "character_editor.hpp"
#include "character_preview.hpp"
#include "host_setup_view.hpp"
#include "gui/ui_runtime.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace multiplayer {
namespace {
constexpr std::array<const char*, 5> actionIds{"play-single", "play-host", "play-join", "create-character", "quit-game"};
constexpr std::array<MenuCommand, 5> commands{MenuCommand::SinglePlayer, MenuCommand::Host, MenuCommand::Join,
                                           MenuCommand::Character, MenuCommand::Quit};
int modifiers(int mods) {
    return ((mods & GLFW_MOD_SHIFT) ? Rml::Input::KM_SHIFT : 0) |
           ((mods & GLFW_MOD_CONTROL) ? Rml::Input::KM_CTRL : 0) |
           ((mods & GLFW_MOD_ALT) ? Rml::Input::KM_ALT : 0) |
           ((mods & GLFW_MOD_SUPER) ? Rml::Input::KM_META : 0);
}
Rml::Input::KeyIdentifier inputKey(int code) {
    using namespace Rml::Input;
    if (code >= GLFW_KEY_A && code <= GLFW_KEY_Z) return KeyIdentifier(KI_A + code - GLFW_KEY_A);
    if (code >= GLFW_KEY_0 && code <= GLFW_KEY_9) return KeyIdentifier(KI_0 + code - GLFW_KEY_0);
    switch (code) {
    case GLFW_KEY_BACKSPACE: return KI_BACK;
    case GLFW_KEY_DELETE: return KI_DELETE;
    case GLFW_KEY_LEFT: return KI_LEFT;
    case GLFW_KEY_RIGHT: return KI_RIGHT;
    case GLFW_KEY_HOME: return KI_HOME;
    case GLFW_KEY_END: return KI_END;
    case GLFW_KEY_SPACE: return KI_SPACE;
    case GLFW_KEY_TAB: return KI_TAB;
    case GLFW_KEY_ENTER: return KI_RETURN;
    case GLFW_KEY_KP_ENTER: return KI_NUMPADENTER;
    case GLFW_KEY_ESCAPE: return KI_ESCAPE;
    case GLFW_KEY_UP: return KI_UP;
    case GLFW_KEY_DOWN: return KI_DOWN;
    default: return KI_UNKNOWN;
    }
}
void setText(Rml::Element& element, const std::string& value) {
    const auto encoded = Rml::StringUtilities::EncodeRml(value);
    if (element.GetInnerRML() != encoded) element.SetInnerRML(encoded);
}
} // namespace

struct MenuView::Impl final : Rml::EventListener {
    std::shared_ptr<viewer::UiRuntime> runtime;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    MenuVideo* video = nullptr;
    Rml::ElementFormControlInput *port = nullptr, *address = nullptr;
    std::unique_ptr<CharacterEditor> editor;
    std::unique_ptr<HostSetupView> host;
    MenuScreen screen = MenuScreen::Choose;
    MenuCommand command = MenuCommand::None;
    int selected = 0, width = 0, height = 0;
    glm::vec2 pointer{-1};
    bool left = false, right = false, suppressCampaignEnterRelease = false;
    struct Input {
        enum Kind { Key, Character, Move, Button, Blur, Wheel } kind;
        int code = 0, action = 0, mods = 0;
        unsigned int codepoint = 0;
        float x = 0, y = 0;
    };
    std::vector<Input> inputs;

    explicit Impl(const std::filesystem::path& directory) : runtime(viewer::UiRuntime::acquire(directory)) {
        runtime->loadMenuFont(directory / "fonts/menu-pixel.ttf");
        context = Rml::CreateContext("main-menu", {960, 600});
        if (!context) throw std::runtime_error("Cannot create main menu context");
        try {
            registerCharacterPreview();
            registerMenuRain();
            MenuVideo::registerElement();
            document = context->LoadDocument((directory / "main-menu.rml").generic_string());
            if (!document) throw std::runtime_error("Cannot load main menu layout");
            video = dynamic_cast<MenuVideo*>(&element("above-town"));
            if (!video) throw std::runtime_error("Missing main menu video element");
            video->configure(directory, runtime->renderer());
            port = dynamic_cast<Rml::ElementFormControlInput*>(&element("setup-port"));
            address = dynamic_cast<Rml::ElementFormControlInput*>(&element("join-address"));
            if (!port || !address) throw std::runtime_error("Missing main menu connection inputs");
            document->AddEventListener("click", this);
            document->AddEventListener("mouseover", this);
            document->Show();
        } catch (...) { Rml::RemoveContext("main-menu"); context = nullptr; throw; }
    }
    ~Impl() override {
        host.reset();
        editor.reset();
        // Remove listeners while their owner is still alive.
        document->RemoveEventListener("click", this);
        document->RemoveEventListener("mouseover", this);
        Rml::RemoveContext("main-menu");
    }
    Rml::Element& element(const char* id) const {
        auto* result = document->GetElementById(id);
        if (!result) throw std::runtime_error(std::string("Missing main menu element: ") + id);
        return *result;
    }
    void select(int row, bool focus = false) {
        selected = row;
        document->SetClass("joining", row >= 0 && commands[row] == MenuCommand::Join);
        element("continue-run").SetClass("selected", row == -1);
        for (int i = 0; i < int(actionIds.size()); ++i) element(actionIds[i]).SetClass("selected", i == row);
        if (focus) element(row == -1 ? "continue-run" : actionIds[row]).Focus();
    }
    void refreshContinue() {
        const auto* run = host ? host->latestCampaignRun() : nullptr;
        document->SetClass("has-continue-run", run != nullptr);
        auto& button = element("continue-run");
        if (run) {
            button.RemoveAttribute("disabled");
            button.SetProperty("tab-index", "auto");
            setText(element("continue-run-name"), "CONTINUE: " + run->name);
            setText(element("continue-run-detail"), std::string("Máriabesnyő / ") +
                (run->singlePlayer ? "Single player" : "Host game") + " / " + std::to_string(run->completed) +
                " of 3 complete / Next: " + campaignMissionTitle(run->completed));
        } else {
            button.SetAttribute("disabled", true);
            button.SetProperty("tab-index", "none");
            if (selected == -1) select(0);
        }
    }
    void continueCampaign() {
        const auto* run = host ? host->latestCampaignRun() : nullptr;
        if (!run) return;
        // Selecting a run refreshes the save list, so retain these values first.
        const auto id = run->id;
        const bool singlePlayer = run->singlePlayer;
        if (host->selectCampaignRun(id))
            command = singlePlayer ? MenuCommand::ContinueSinglePlayer : MenuCommand::ContinueHost;
    }
    void theme(bool modern) {
        document->SetClass("classic", !modern);
        document->SetClass("modern", modern);
        element("theme-classic").SetClass("active", !modern);
        element("theme-modern").SetClass("active", modern);
    }
    void ProcessEvent(Rml::Event& event) override {
        if ((screen == MenuScreen::Host || screen == MenuScreen::SinglePlayer) && host && host->campaignDialogOpen()) return;
        for (auto* target = event.GetTargetElement(); target && target != document; target = target->GetParentNode()) {
            const auto& id = target->GetId();
            if (event.GetId() == Rml::EventId::Click) {
                if (id == "theme-classic") { theme(false); return; }
                if (id == "theme-modern") { theme(true); return; }
                if (id == "character-back" && !editor) { command = MenuCommand::Back; return; }
                if (id == "loading-cancel") { command = MenuCommand::Cancel; return; }
                if (id == "hosting-rejoin" && screen == MenuScreen::HostingOnly) { command = MenuCommand::Join; return; }
                if (screen == MenuScreen::Host || screen == MenuScreen::SinglePlayer) {
                    if (id == "host-back") { command = MenuCommand::Back; return; }
                    if (id == "host-start" && host && host->canStart()) { command = MenuCommand::StartHost; return; }
                }
            }
            if (screen != MenuScreen::Choose) continue;
            if (event.GetId() == Rml::EventId::Mouseover && editing()) return;
            if (id == "continue-run" && host && host->latestCampaignRun()) {
                select(-1);
                if (event.GetId() == Rml::EventId::Click) continueCampaign();
                return;
            }
            for (int i = 0; i < int(actionIds.size()); ++i) if (id == actionIds[i]) {
                select(i);
                if (event.GetId() == Rml::EventId::Click) command = commands[i];
                return;
            }
        }
    }
    void blur() {
        if (auto* focused = context->GetFocusElement()) focused->Blur();
    }
    bool editing() const {
        return dynamic_cast<Rml::ElementFormControlInput*>(context->GetFocusElement()) != nullptr;
    }
    void focusField(Rml::ElementFormControlInput& field) {
        field.Focus();
        const int end = int(field.GetValue().size());
        field.SetSelectionRange(end, end);
    }
    void campaignDialogKey(const Input& input) {
        const bool pressed = input.action != GLFW_RELEASE;
        if (input.code == GLFW_KEY_ESCAPE) {
            if (pressed) host->dismissCampaignDialog();
            return;
        }
        std::vector<Rml::Element*> controls;
        const bool deleting = element("campaign-delete-confirm").IsVisible(true);
        if (deleting) {
            controls = {&element("campaign-dialog-cancel"), &element("campaign-delete-confirm")};
        } else {
            for (const auto* id : {"campaign-rename", "campaign-rename-save", "campaign-archive", "campaign-delete", "campaign-dialog-cancel"}) {
                auto& control = element(id);
                if (control.IsVisible(true)) controls.push_back(&control);
            }
        }
        auto* focused = context->GetFocusElement();
        const auto found = std::find(controls.begin(), controls.end(), focused);
        if (input.code == GLFW_KEY_TAB) {
            if (pressed && !controls.empty()) {
                const int count = int(controls.size());
                const int previous = found == controls.end() ? ((input.mods & GLFW_MOD_SHIFT) ? 0 : count - 1) : int(found - controls.begin());
                auto* next = controls[(previous + ((input.mods & GLFW_MOD_SHIFT) ? count - 1 : 1)) % count];
                if (auto* field = dynamic_cast<Rml::ElementFormControlInput*>(next)) focusField(*field);
                else next->Focus();
            }
            return;
        }
        if (input.code == GLFW_KEY_ENTER || input.code == GLFW_KEY_KP_ENTER) {
            if (pressed && (found == controls.end() || editing())) {
                element(editing() && !deleting ? "campaign-rename-save" : "campaign-dialog-cancel").Focus();
                suppressCampaignEnterRelease = true;
                return;
            }
        } else if ((input.code == GLFW_KEY_UP || input.code == GLFW_KEY_DOWN) && !editing()) return;
        const auto translated = inputKey(input.code);
        if (translated != Rml::Input::KI_UNKNOWN && found != controls.end()) {
            if (pressed) context->ProcessKeyDown(translated, modifiers(input.mods));
            else context->ProcessKeyUp(translated, modifiers(input.mods));
        }
    }
    void key(const Input& input) {
        const int code = input.code, mods = modifiers(input.mods);
        const bool pressed = input.action != GLFW_RELEASE;
        if (!pressed && suppressCampaignEnterRelease && (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER)) {
            suppressCampaignEnterRelease = false;
            return;
        }
        if (screen == MenuScreen::Host || screen == MenuScreen::SinglePlayer) {
            if (host && host->campaignDialogOpen()) { campaignDialogKey(input); return; }
            if (pressed && code == GLFW_KEY_ESCAPE) {
                auto* select = dynamic_cast<Rml::ElementFormControlSelect*>(context->GetFocusElement());
                if (select && select->IsSelectBoxVisible()) select->CancelSelectBox();
                else if (editing()) blur();
                else command = MenuCommand::Back;
                return;
            }
            if (pressed && editing() && (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER)) { blur(); return; }
            if (pressed && (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER) && !context->GetFocusElement()) {
                if (host && host->canStart()) command = MenuCommand::StartHost;
                return;
            }
            const auto translated = inputKey(code);
            if (translated != Rml::Input::KI_UNKNOWN) {
                if (pressed) context->ProcessKeyDown(translated, mods); else context->ProcessKeyUp(translated, mods);
            }
            return;
        }
        if (screen == MenuScreen::Character && editor && editor->dialogOpen()) {
            if (pressed) editor->dialogKey(code, input.mods & GLFW_MOD_SHIFT);
            return;
        }
        if (screen == MenuScreen::Character && editor && input.action == GLFW_PRESS && (input.mods & GLFW_MOD_CONTROL)) {
            if (code == GLFW_KEY_S) { editor->save(); return; }
            if (code == GLFW_KEY_N) { editor->newCharacter(); return; }
        }
        if (screen == MenuScreen::Loading || screen == MenuScreen::HostingOnly) {
            if (input.action == GLFW_PRESS && code == GLFW_KEY_ESCAPE) command = MenuCommand::Cancel;
            if (input.action == GLFW_PRESS && code == GLFW_KEY_ENTER && screen == MenuScreen::HostingOnly) command = MenuCommand::Join;
            return;
        }
        if (pressed && code == GLFW_KEY_TAB) {
            std::vector<Rml::ElementFormControlInput*> fields{address};
            if (screen == MenuScreen::Character) {
                fields.clear();
                for (const auto* id : {"character-name", "base-color", "brush-color", "face-color", "clothes-color"})
                    if (element(id).IsVisible(true)) fields.push_back(dynamic_cast<Rml::ElementFormControlInput*>(&element(id)));
            }
            const auto found = std::find(fields.begin(), fields.end(), context->GetFocusElement());
            const int previous = found == fields.end() ? int(fields.size()) : int(found - fields.begin());
            const int count = int(fields.size()) + 1;
            const int next = (previous + ((input.mods & GLFW_MOD_SHIFT) ? count - 1 : 1)) % count;
            if (next == int(fields.size())) blur();
            else {
                if (fields[next] == address && document->IsClassSet("modern")) {
                    select(2);
                    // Tab and a paste may be queued in the same frame.
                    document->UpdateDocument();
                }
                focusField(*fields[next]);
            }
            return;
        }
        if (editing()) {
            if (pressed && (code == GLFW_KEY_ESCAPE || code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER)) { blur(); return; }
            const auto translated = inputKey(code);
            if (translated != Rml::Input::KI_UNKNOWN) {
                if (pressed) context->ProcessKeyDown(translated, mods); else context->ProcessKeyUp(translated, mods);
            }
            return;
        }
        if (!pressed) return;
        if (screen == MenuScreen::Character) {
            if (code == GLFW_KEY_ESCAPE) { if (editor) editor->requestBack(); else command = MenuCommand::Back; }
            return;
        }
        if (code == GLFW_KEY_ESCAPE) command = MenuCommand::Quit;
        else if (code == GLFW_KEY_UP) {
            const int first = host && host->latestCampaignRun() ? -1 : 0;
            select(selected == first ? 4 : selected - 1, true);
        } else if (code == GLFW_KEY_DOWN) {
            const int first = host && host->latestCampaignRun() ? -1 : 0;
            select(selected == 4 ? first : selected + 1, true);
        } else if (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER) {
            if (selected == -1) continueCampaign(); else command = commands[selected];
        } else if (code >= GLFW_KEY_1 && code <= GLFW_KEY_5) command = commands[code - GLFW_KEY_1];
    }
    void processInput() {
        if (editor) editor->focusPendingInput();
        for (const auto& input : inputs) {
            switch (input.kind) {
            case Input::Key: key(input); break;
            case Input::Character:
                if (screen != MenuScreen::Loading && editing() && input.codepoint >= 32 && input.codepoint <= 0x10ffff && (!editor || !editor->dialogOpen()))
                    context->ProcessTextInput(Rml::Character(input.codepoint));
                break;
            case Input::Move: pointer = {input.x * width, input.y * height}; context->ProcessMouseMove(int(pointer.x), int(pointer.y), 0); break;
            case Input::Button:
                if (input.code == 0) left = input.action != 0; else if (input.code == 1) right = input.action != 0;
                if (input.action) context->ProcessMouseButtonDown(input.code, modifiers(input.mods));
                else context->ProcessMouseButtonUp(input.code, modifiers(input.mods));
                break;
            case Input::Blur: left = right = false; blur(); context->ProcessMouseLeave(); break;
            case Input::Wheel: context->ProcessMouseWheel(-input.y, 0); break;
            }
            if (editor) editor->focusPendingInput();
        }
        inputs.clear();
        if (screen == MenuScreen::Character && editor) editor->refresh();
        updateCharacterPreview(*document, pointer, left, right, screen == MenuScreen::Character && editor && editor->previewInteractive());
    }
};

MenuView::MenuView(const std::filesystem::path& directory) : impl_(std::make_unique<Impl>(directory)) {}
MenuView::~MenuView() = default;
void MenuView::configureHost(const Options& defaults, const std::vector<std::filesystem::path>& directories,
                             const std::filesystem::path& campaignDirectory) {
    impl_->host = std::make_unique<HostSetupView>(*impl_->document, defaults, directories, campaignDirectory);
    impl_->refreshContinue();
}
std::filesystem::path MenuView::preloadMap() const {
    return impl_->host->preloadMap();
}
ServerOptions MenuView::hostOptions(bool singlePlayer) {
    if (!impl_->host) throw std::runtime_error("Host setup is not configured");
    return impl_->host->options(singlePlayer);
}
void MenuView::editCharacter(CharacterCreation& creation,bool reload) {
    if (!impl_->editor) impl_->editor = std::make_unique<CharacterEditor>(*impl_->document, creation);
    else if (reload) impl_->editor->refresh(true);
    bindCharacterPreview(*impl_->document, creation, impl_->runtime->renderer());
}
void MenuView::connection(const std::string& port, const std::string& address) {
    impl_->port->SetValue(port); impl_->address->SetValue(address);
}
std::string MenuView::port() const { return impl_->port->GetValue(); }
std::string MenuView::address() const { return impl_->address->GetValue(); }
void MenuView::stopBackground() { impl_->video->stop(); }
MenuWeather MenuView::draw(MenuScreen screen, const std::string& message, const std::string& face, int width, int height) {
    auto& self = *impl_;
    const bool setup = screen == MenuScreen::Host || screen == MenuScreen::SinglePlayer;
    const bool enteringSetup = self.screen != screen && setup;
    const bool enteringChoose = self.screen != screen && screen == MenuScreen::Choose;
    if ((enteringSetup || enteringChoose) && self.host) self.host->refreshCampaignProgress();
    if (enteringChoose) self.refreshContinue();
    if (self.screen != screen) { self.blur(); self.screen = screen; }
    self.document->SetClass("choosing", screen == MenuScreen::Choose);
    self.document->SetClass("creating", screen == MenuScreen::Character);
    const bool hostingOnly = screen == MenuScreen::HostingOnly;
    self.document->SetClass("loading", screen == MenuScreen::Loading || hostingOnly);
    self.document->SetClass("hosting-only", hostingOnly);
    setText(self.element("loading-heading"), hostingOnly ? "SERVER RUNNING" : "PREPARING SESSION");
    setText(self.element("loading-cancel"), hostingOnly ? "ESC - END HOSTING" : "ESC - CANCEL");
    self.document->SetClass("hosting", setup);
    self.document->SetClass("single-player", screen == MenuScreen::SinglePlayer);
    self.document->SetClass("has-message", !message.empty());
    setText(self.element("menu-title"), screen == MenuScreen::Character ? "CHARACTERS" :
        screen == MenuScreen::SinglePlayer ? "SINGLE PLAYER" : screen == MenuScreen::Host ? "HOST GAME" : "GODOLLO");
    setText(self.element("menu-subtitle"), hostingOnly ? "" : screen == MenuScreen::Character ? "YOUR CHARACTERS / LOCAL STUDIO" :
        setup ? "CHOOSE A CATEGORY, SCENARIO AND SESSION OPTIONS" : "CHOOSE YOUR NEXT SESSION");
    setText(self.element("host-network-note"), screen == MenuScreen::SinglePlayer ?
        "A private, offline session. Your scenario and session options are kept when you return." :
        "Friends join by IP address and UDP port. Internet play may need router/firewall setup.");
    setText(self.element("menu-message"), message);
    setText(self.element("loading-message"), message);
    if (!self.editor) setText(self.element("face-name"), face);
    if (screen == MenuScreen::Character && self.editor) self.editor->refresh();
    if (self.width != width || self.height != height) {
        self.width = width; self.height = height;
        self.context->SetDimensions({width, height});
        self.context->SetDensityIndependentPixelRatio(std::min(float(width) / 960, float(height) / 600));
    }
    self.runtime->renderer().render(*self.context, width, height, [&] {
        if (enteringSetup && self.host && self.host->canStart()) self.element("host-start").Focus();
        self.processInput();
        setText(self.element("host-start"), self.host ? self.host->startLabel(screen == MenuScreen::SinglePlayer) :
            screen == MenuScreen::SinglePlayer ? "START PLAYING" : "START HOSTING");
    });
    if (!self.video->IsVisible(true)) {
        stopBackground();
        return MenuWeather::Silent;
    }
    return self.video->lightning() ? MenuWeather::Lightning : MenuWeather::Rain;
}
void MenuView::key(int key, int action, int modifiers) { impl_->inputs.push_back({Impl::Input::Key, key, action, modifiers}); }
void MenuView::character(unsigned int codepoint) {
    Impl::Input input{Impl::Input::Character}; input.codepoint = codepoint; impl_->inputs.push_back(input);
}
void MenuView::pointer(float x, float y) {
    Impl::Input input{Impl::Input::Move}; input.x = x; input.y = y; impl_->inputs.push_back(input);
}
void MenuView::button(int button, bool pressed, int modifiers) { impl_->inputs.push_back({Impl::Input::Button, button, int(pressed), modifiers}); }
void MenuView::wheel(float notches) { Impl::Input input{Impl::Input::Wheel}; input.y = notches; impl_->inputs.push_back(input); }
void MenuView::focusLost() { impl_->inputs.push_back({Impl::Input::Blur}); }
MenuCommand MenuView::takeCommand() {
    const auto command = impl_->command; impl_->command = MenuCommand::None;
    if (impl_->editor && impl_->editor->takeBackRequested()) return MenuCommand::Back;
    return command;
}
glm::ivec4 MenuView::previewViewport() const {
    const auto& self = *impl_;
    auto& preview = self.element("character-preview");
    const auto offset = preview.GetAbsoluteOffset(Rml::BoxArea::Content), size = preview.GetBox().GetSize(Rml::BoxArea::Content);
    return {int(offset.x), self.height - int(offset.y + size.y), int(size.x), int(size.y)};
}
} // namespace multiplayer
