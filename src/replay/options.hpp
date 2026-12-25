#pragma once
#include <optional>
#include <stdexcept>
#include <string_view>

namespace viewer::replay {
enum class Mode { Combined, Clean, Layers };

struct Options {
    std::optional<bool> enabled;
    std::optional<Mode> onExit;
    int fps = 60;

    void setRate(std::string_view value) {
        if (value != "30" && value != "60") throw std::invalid_argument("--replay-fps requires 30 or 60");
        fps = value == "30" ? 30 : 60;
    }
    void saveOnExit(std::string_view value) {
        if (value == "with-hud") onExit = Mode::Combined;
        else if (value == "clean") onExit = Mode::Clean;
        else if (value == "layers") onExit = Mode::Layers;
        else throw std::invalid_argument("--save-replay requires with-hud, clean or layers");
        enabled = true;
    }
};
inline constexpr auto help =
    "  --[no-]replay       Last 60 s in memory (on in interactive play). F6 toggles recording.\n"
    "  --replay-fps 30|60  Capture rate (default 60). F11 saves with HUD, Shift+F11 clean, Ctrl+F11 layers.\n"
    "  --save-replay MODE  Save on exit too, using with-hud, clean or layers. Requires FFmpeg.\n";
} // namespace viewer::replay
