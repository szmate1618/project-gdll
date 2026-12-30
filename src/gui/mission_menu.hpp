#pragma once
#include "hud_pointer.hpp"
#include <optional>
#include <glm/vec2.hpp>
#include <vector>
#include <string>

namespace Rml { class ElementDocument; }
namespace viewer {
struct PresentationViewport;
enum class MissionMenuMode { Standard, Campaign, Victory, Death };
enum class MissionMenuKey { Previous, Next, Activate };
enum class MissionMenuAction { Resume, Abandon, Report, SaveAndExit };
class MissionMenu {
public:
    explicit MissionMenu(Rml::ElementDocument& document) : document_(document) {}
    void open();
    void configure(MissionMenuMode mode,const std::string& name,const std::string& notice,
                   const std::string& debriefing, bool reports, bool canSaveAndExit);
    void key(MissionMenuKey key);
    void process(const std::vector<HudPointerEvent>& events, int width, int height,
                 const PresentationViewport& presentation);
    bool cancelConfirmation(); // Escape first returns from confirmation to the menu.
    std::optional<MissionMenuAction> takeAction();
private:
    void activate(const std::string& id);
    const char* selectedButton() const;
    void updateFocus();
    Rml::ElementDocument& document_;
    glm::vec2 pointer_{-1};
    std::string pressed_;
    MissionMenuMode mode_ = MissionMenuMode::Standard;
    bool confirming_ = false, reports_ = false, canSaveAndExit_ = false;
    int selected_ = 0;
    std::optional<MissionMenuAction> action_;
};
}
