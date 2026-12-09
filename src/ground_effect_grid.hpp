#pragma once

#include <glm/vec2.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace viewer {

// World-cell placement must be repeatable after revisiting a region. Use
// unsigned arithmetic so negative map coordinates wrap deterministically.
inline std::uint32_t groundCellSeed(glm::ivec2 cell) {
    std::uint32_t seed = std::uint32_t(cell.x) * 0x9e3779b9u ^ std::uint32_t(cell.y) * 0x85ebca6bu;
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    return seed ^ (seed >> 16);
}

// Cache both occupied and empty cells. Gather in world order for stable
// blending, querying just the new row or column when crossing a boundary.
template<class Instance, int Radius>
class GroundEffectGrid {
    static constexpr int side = 2 * Radius + 1;
    struct Cell {
        glm::ivec2 position{0};
        std::optional<Instance> instance;
    };
    std::array<Cell, side * side> cells_;
    std::optional<glm::ivec2> center_;

public:
    using Instances = std::array<Instance, side * side>;
    bool centeredAt(glm::ivec2 cell) const { return center_ && *center_ == cell; }

    template<class Place>
    std::size_t gather(glm::ivec2 center, Instances& output, Place place) {
        const auto wrap = [](int v) { return (v % side + side) % side; };
        std::size_t count = 0;
        for (int z = center.y - Radius; z <= center.y + Radius; ++z) {
            for (int x = center.x - Radius; x <= center.x + Radius; ++x) {
                auto& cell = cells_[wrap(z) * side + wrap(x)];
                const glm::ivec2 position(x, z);
                if (!center_ || cell.position != position) cell = {position, place(position)};
                if (cell.instance) output[count++] = *cell.instance;
            }
        }
        center_ = center;
        return count;
    }
};
} // namespace viewer
