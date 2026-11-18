#pragma once

#include "occlusion_tiles.hpp"

namespace viewer {
// A straight sight line crosses each axis of this building-local grid in one
// direction. Each shared face stores only the apertures that might transmit it.
class IndoorPortalGrid {
public:
    // The builder erodes coverage and the traversal opens grazing faces using
    // the same maximum plane deviation (metres) and minimum ray incidence.
    static constexpr double planeTolerance = .045, minimumCosine = .10;
    using Cuts = std::array<std::vector<float>, 3>;
    using Aperture = std::array<glm::vec3, 4>;
    IndoorPortalGrid(glm::vec3 origin, glm::vec3 along, Cuts cuts);
    glm::vec3 world(glm::vec3 local) const;
    void setOpenings(std::size_t cell, int side, std::vector<Aperture> openings);
    std::size_t index(glm::ivec3 cell) const;
    std::optional<OcclusionView> evaluate(glm::vec3 eye, const glm::mat4& view,
        const glm::mat4& projection, int width, int height);

private:
    struct Face {
        Aperture corners;
        std::vector<Aperture> openings;
        float coordinate;
    };
    struct Link { std::size_t face, next; };
    glm::vec3 origin_, along_, across_;
    Cuts cuts_;
    glm::ivec3 dimensions_{0};
    std::vector<Face> faces_;
    std::vector<std::array<Link, 6>> cells_;
    std::vector<OcclusionTiles::TileMask> incoming_;
};
} // namespace viewer
