#pragma once

#include "indoor_portal_grid.hpp"
#include "model_visibility.hpp"

namespace viewer {
struct HouseFloorplan;

// Geometry is owned by the cache. Only immutable map draw IDs survive streaming.
struct BuildingPortals {
    IndoorPortalGrid grid;
    std::vector<std::size_t> detailedWalls;
    bool wallsAreLive(const Model& scene, const ModelVisibility& visibility, glm::vec3 eye,
                      const glm::mat4& projection, float cacheDistance) const;
};

bool looksThroughInteriorDoor(const HouseFloorplan& plan, glm::vec3 eye, const glm::mat4& view);
std::optional<BuildingPortals> buildIndoorPortals(const HouseFloorplan& plan, const Model& scene,
                                                  const ModelVisibility& visibility);
} // namespace viewer
