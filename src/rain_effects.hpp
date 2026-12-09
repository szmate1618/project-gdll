#pragma once

namespace viewer {
// Local rendering choices, used only while rain is active.
struct RainEffects {
    bool wetAsphalt = true;
    bool splashes = true;
    bool puddles = true;
    bool tireSpray = true;
};
} // namespace viewer
