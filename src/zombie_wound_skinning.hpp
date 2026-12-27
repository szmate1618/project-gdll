#pragma once

#include "zombie_wounds.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace viewer {

// Skin a single source vertex in asset space, including meshes without weights.
glm::vec3 posedWoundVertex(const AnimatedModel& asset, std::size_t primitive, std::size_t vertex,
                           const std::vector<glm::mat4>& palette);

// Immutable per-asset hit geometry. Only positions depend on the actor's pose.
// The compact point indices never escape the query. Triangle IDs still refer
// to the original mesh, with the intact closure triangles appended.
struct ZombieWoundSkin {
    struct Triangle {
        std::size_t id;
        std::array<std::size_t, 3> points;
    };
    std::vector<Triangle> triangles;

    ZombieWoundSkin(const AnimatedModel& asset, const ZombieWoundGeometry& geometry);
    std::vector<glm::vec3> pose(const AnimatedModel& asset, const std::vector<glm::mat4>& palette) const;

private:
    struct Source { std::size_t primitive, vertex; };
    std::vector<Source> singles_;

    using Lanes = std::array<float, 8>;
    struct Batch {
        Lanes x, y, z;
        std::size_t first, count;
    };
    struct Influence {
        std::uint32_t bone;
        Lanes weights;
    };
    std::vector<Batch> batches_;
    std::vector<Influence> influences_;
    void poseBatches(const std::vector<glm::mat4>& palette, glm::vec3* output) const;
};

} // namespace viewer
