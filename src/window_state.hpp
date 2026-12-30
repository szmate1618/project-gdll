#pragma once

#include <cstdint>
#include <string_view>

namespace viewer {
// Every generated building uses one pattern throughout the facade. Most of the
// source rectangles have identical sizes, so width alone cannot select a type.
inline bool doubleWindows(std::string_view building) {
    std::uint32_t hash = 2166136261u;
    for (unsigned char c : building) hash = (hash ^ c) * 16777619u;
    return hash % 3 != 0;
}

// Map-local ID = 2 * opening + side, left to right when viewed from outside.
// Quantization is shared by simulation, rendering, saves and replication.
struct WindowState {
    std::uint32_t id = 0;
    std::uint16_t angle = 0, breakAngle = 0; // 0..9000 hundredths of a degree inward.
    std::uint8_t u = 0, v = 0; // 1..255 within the glass. Zero pair means intact.
    bool outward = false; // Initial direction of fragment travel.
    std::uint32_t breakTick = 0;
    bool broken() const { return u != 0; }
    bool cutsWall() const { return angle || broken(); }
    bool valid() const {
        return angle <= 9000 && breakAngle <= 9000 && ((u && v) ||
            (!u && !v && !outward && !breakAngle && !breakTick));
    }
};
} // namespace viewer
