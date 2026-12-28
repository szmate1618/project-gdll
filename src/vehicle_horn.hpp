#pragma once

#include <glm/vec3.hpp>
#include <array>
#include <cstddef>

namespace viewer {
// A listener gets at most four positional loops. Car IDs keep voices attached
// to moving vehicles even as the nearest-first order changes.
enum class HornType { car, ural, kei };
struct HornSource {
    std::size_t car = 0;
    HornType type = HornType::car;
    glm::vec3 position{0}; // World metres, just behind the grille.
    float pitch = 1, gain = 0;
};
using HornMix = std::array<HornSource, 4>;
} // namespace viewer
