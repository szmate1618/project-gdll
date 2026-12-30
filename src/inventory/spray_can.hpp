#pragma once

#include "item_model.hpp"
#include <array>
#include <cstdint>
#include <string_view>

namespace viewer {
struct SprayColor {
    const char* id;
    const char* name;
    glm::vec3 rgb;
};
// Stable palette order is shared by equipment slots and the network protocol.
inline constexpr std::array<SprayColor,6> sprayColors{{
    {"spray_red", "Red spray paint", {.96f,.055f,.035f}},
    {"spray_yellow", "Yellow spray paint", {1.f,.82f,.025f}},
    {"spray_blue", "Blue spray paint", {.035f,.35f,1.f}},
    {"spray_white", "White spray paint", {.98f,.98f,.95f}},
    {"spray_black", "Black spray paint", {.024f,.025f,.03f}},
    {"spray_beige", "Beige spray paint", {.87f,.78f,.62f}}
}};
inline constexpr float sprayCapacityLitres = .4f;
inline constexpr float sprayDurationSeconds = 45.f;
inline constexpr std::uint8_t noSprayColor = 255;

inline std::uint8_t sprayColorIndex(std::string_view id) {
    for (std::uint8_t i=0; i<sprayColors.size(); ++i)
        if (id==sprayColors[i].id) return i;
    return noSprayColor;
}
ItemModelConfig sprayCanModel(std::uint8_t color);
} // namespace viewer
