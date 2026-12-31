#pragma once
#include "mission.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace multiplayer {
class MenuView;
class CharacterCreation;
class BriefingView {
public:
    explicit BriefingView(const std::filesystem::path& directory);
    ~BriefingView();
    void draw(const MissionStatus& status, std::uint32_t self, int width, int height);
    void pointer(float x,float y);
    void setEditor(MenuView* menu, std::function<CharacterCreation&()> characters);
    void button(bool pressed,int button=0,int modifiers=0);
    void key(int code,int action,int modifiers=0);
    void character(unsigned codepoint);
    void wheel(float amount);
    void focusLost();
    bool editing() const;
    std::optional<MissionControl> takeControl();
    bool takeLeave();
    void enableReports(bool enabled);
    bool takeReport();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace multiplayer
