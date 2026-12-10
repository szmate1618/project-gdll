#pragma once

namespace viewer {
// Local rendering choices for rain and drying roads.
struct RainEffects {
    bool wetAsphalt = true;
    bool splashes = true;
    bool puddles = true;
    bool tireSpray = true;
    bool roofRunoff = true;
};
} // namespace viewer
