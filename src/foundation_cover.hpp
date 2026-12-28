#pragma once

#include "terrain_horizon.hpp"

namespace viewer {

// Load-time proof that an entire foundation triangle is below the rendered
// terrain. Operates on generated local east/north/up geometry only.
class FoundationCover {
public:
    explicit FoundationCover(const Model& model);
    bool buried(std::size_t primitive, glm::dvec3 a, glm::dvec3 b, glm::dvec3 c) const;

private:
    TerrainHorizon grid_;
    const Primitive* terrain_ = nullptr;
    std::vector<bool> aligned_;
};

} // namespace viewer
