#pragma once
#include <optional>
#include <stdexcept>
#include <string_view>

namespace viewer::replay {
enum class Mode { Portable, Combined, Clean, Layers };

struct Options {
    std::optional<bool> enabled;
    std::optional<Mode> onExit;
    int fps = 60;

    void setRate(std::string_view value) {
        if (value != "30" && value != "60") throw std::invalid_argument("--replay-fps requires 30 or 60");
        fps = value == "30" ? 30 : 60;
    }
    void saveOnExit(std::string_view value) {
        if (value == "portable") onExit = Mode::Portable;
        else if (value == "with-hud") onExit = Mode::Combined;
        else if (value == "clean") onExit = Mode::Clean;
        else if (value == "layers") onExit = Mode::Layers;
        else throw std::invalid_argument("--save-replay requires portable, with-hud, clean or layers");
        enabled = true;
    }
};
inline constexpr auto help =
    "  --[no-]replay       Last 60 s in memory (on in interactive play). F6 toggles recording.\n"
    "  --replay-fps 30|60  Capture rate (default 60). F11 saves clean video and separate HUD data.\n"
    "                      Shift+F11 saves one video with the HUD visible.\n"
    "  --save-replay MODE  Save on exit too, using portable, with-hud, clean or layers.\n";
} // namespace viewer::replay
