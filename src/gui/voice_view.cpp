#include "voice_view.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <stdexcept>
#include <utility>

namespace viewer {
VoiceView::VoiceView(Rml::ElementDocument& document) {
    const auto get = [&](const char* id) {
        auto* element = document.GetElementById(id);
        if (!element) throw std::runtime_error(std::string("Missing voice control: ") + id);
        return element;
    };
    panel_ = get("voice-panel"); microphone_ = get("voice-mute"); headphones_ = get("voice-deafen");
    speakers_ = get("voice-speakers");
    microphoneLabel_ = get("voice-mute-label"); headphonesLabel_ = get("voice-deafen-label");
}
void VoiceView::update(bool visible, const VoiceStatus& status, const std::vector<std::string>& speakers) {
    panel_->SetProperty("display", visible ? "block" : "none");
    const bool muted = status.muted || status.deafened;
    microphone_->SetClass("off", muted || !status.available);
    microphone_->SetClass("transmitting", status.transmitting);
    headphones_->SetClass("off", status.deafened || !status.available);
    const std::string microphoneLabel = !status.available ? "NO AUDIO" : muted ? "MUTED" : status.transmitting ? "TALKING" : "MIC ON";
    const std::string headphonesLabel = !status.available ? "NO AUDIO" : status.deafened ? "DEAFENED" : "VOICE ON";
    if (microphoneLabel_->GetInnerRML() != microphoneLabel) microphoneLabel_->SetInnerRML(microphoneLabel);
    if (headphonesLabel_->GetInnerRML() != headphonesLabel) headphonesLabel_->SetInnerRML(headphonesLabel);
    microphone_->SetAttribute("title", muted ? "Unmute microphone" : "Mute microphone");
    headphones_->SetAttribute("title", status.deafened ? "Enable incoming voice" : "Deafen (also mutes microphone)");
    std::string text;
    for (const auto& speaker : speakers) {
        if (!text.empty()) text += "<br />";
        text += Rml::StringUtilities::EncodeRml(speaker);
    }
    if (speakers_->GetInnerRML() != text) speakers_->SetInnerRML(text);
}
bool VoiceView::contains(Rml::Element& element) const {
    if (!element.IsVisible(true)) return false;
    const auto position = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return pointer_.x >= position.x && pointer_.y >= position.y && pointer_.x < position.x + size.x && pointer_.y < position.y + size.y;
}
std::vector<HudPointerEvent> VoiceView::process(const std::vector<HudPointerEvent>& events, bool mouseCaptured,
    int width, int height, const PresentationViewport& presentation) {
    std::vector<HudPointerEvent> remaining;
    for (const auto& event : events) {
        if (event.action == HudPointerAction::Cancel || mouseCaptured) pressed_ = nullptr;
        if (event.action == HudPointerAction::Move) pointer_ = presentation.scenePointer(event.x, event.y, width, height);
        if (!mouseCaptured && event.action == HudPointerAction::Press) {
            if (contains(*microphone_)) pressed_ = microphone_;
            else if (contains(*headphones_)) pressed_ = headphones_;
            if (pressed_) continue;
        }
        if (event.action == HudPointerAction::Release && pressed_) {
            auto* pressed = std::exchange(pressed_, nullptr);
            if (contains(*pressed)) actions_.push_back(pressed == microphone_ ? VoiceAction::ToggleMute : VoiceAction::ToggleDeafen);
            continue;
        }
        remaining.push_back(event);
    }
    microphone_->SetClass("hovered", !mouseCaptured && contains(*microphone_));
    headphones_->SetClass("hovered", !mouseCaptured && contains(*headphones_));
    return remaining;
}
std::vector<VoiceAction> VoiceView::takeActions() { return std::exchange(actions_, {}); }
}
