#pragma once

#include "model.hpp"

#include <memory_resource>

namespace viewer {
// Only the wall shading cache needs normals after upload. Positions and
// triangle order are also used by floor plans, portals and occlusion.
struct BuildingGeometry {
    explicit BuildingGeometry(std::pmr::memory_resource* arena)
        : positions(arena), wallNormals(arena), indices(arena), normalIds(arena) {}
    std::pmr::vector<glm::vec3> positions, wallNormals;
    std::pmr::vector<std::uint16_t> indices, normalIds;
};

class BuildingMeshView {
public:
    explicit BuildingMeshView(const Primitive& mesh) : mesh_(mesh), geometry_(mesh.buildingGeometry.get()) {}

    std::size_t vertexCount() const {
        return geometry_ ? geometry_->positions.size() : mesh_.vertices.size();
    }
    std::size_t indexCount() const {
        return geometry_ ? geometry_->indices.size() : mesh_.indices.size();
    }
    const glm::vec3& position(std::size_t i) const {
        return geometry_ ? geometry_->positions.at(i) : mesh_.vertices.at(i).position;
    }
    std::uint32_t index(std::size_t i) const {
        return geometry_ ? geometry_->indices[i] : mesh_.indices[i];
    }
    const glm::vec3& indexedPosition(std::size_t i) const {
        return position(index(i));
    }
    // Only for materials with a wall finish.
    const glm::vec3& wallNormal(std::size_t i) const {
        return geometry_ ? geometry_->wallNormals[geometry_->normalIds.at(i)] : mesh_.vertices.at(i).normal;
    }

private:
    const Primitive& mesh_;
    const BuildingGeometry* geometry_;
};

// Terminal upload step on the graphical replica. All CPU queries stay resident.
void compactBuildingGeometry(Model& model);
} // namespace viewer
