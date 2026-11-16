#pragma once
#include "mission.hpp"
#include <filesystem>
#include <memory>
#include <optional>

namespace multiplayer {
class BriefingView {
public:
    explicit BriefingView(const std::filesystem::path& directory);
    ~BriefingView();
    void draw(const MissionStatus& status, std::uint32_t self, int width, int height);
    void pointer(float x,float y);
    void button(bool pressed);
    void key(int code,int action);
    std::optional<MissionControl> takeControl();
    bool takeLeave();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace multiplayer
