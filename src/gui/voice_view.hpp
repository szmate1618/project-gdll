#pragma once
#include "voice_settings.hpp"
#include "hud_pointer.hpp"
#include <glm/vec2.hpp>
#include <vector>
#include <string>
namespace Rml { class Element; class ElementDocument; }
namespace viewer {
struct PresentationViewport;
class VoiceView {
public:
    explicit VoiceView(Rml::ElementDocument& document);
    void update(bool visible, const VoiceStatus& status, const std::vector<std::string>& speakers);
    std::vector<HudPointerEvent> process(const std::vector<HudPointerEvent>& events, bool mouseCaptured,
        int width, int height, const PresentationViewport& presentation);
    std::vector<VoiceAction> takeActions();
private:
    bool contains(Rml::Element& element) const;
    Rml::Element *panel_, *microphone_, *headphones_, *speakers_, *microphoneLabel_, *headphonesLabel_;
    glm::vec2 pointer_{-1};
    Rml::Element* pressed_ = nullptr;
    std::vector<VoiceAction> actions_;
};
}
