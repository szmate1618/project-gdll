#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>
#include <glm/glm.hpp>

namespace viewer {
struct VisibilityBounds;
struct OcclusionSurface {
    std::vector<glm::vec3> points;
    std::vector<std::array<std::size_t,2>> boundary;
};

// A tile counts only when opaque geometry covers its entire area. The query
// frustum contains the foreground and every possible view through open tiles.
struct OcclusionView {
    glm::mat4 query;
    int coveredTiles = 0;
    bool full = false, cropped = false;
    struct Cone {
        std::array<glm::vec4, 5> planes;
        std::array<glm::vec3, 5> magnitudes;
        int count = 0;
    };
    std::array<Cone, 4> cones;
    int coneCount = 0;
    bool hides(const VisibilityBounds& bounds) const;
};

class OcclusionTiles {
public:
    OcclusionTiles(const glm::mat4& projection, int width, int height, float depthLimit, bool fullViewOnly = false);
    bool fullViewCovered() const { return fullViewOnly_ && depths_[0] > 0; }
    void add(const glm::vec3* points, int count, bool doubleSided, const glm::mat4& view);
    void add(const OcclusionSurface& surface, const glm::mat4& view);
    std::optional<OcclusionView> result(const glm::mat4& projection, const glm::mat4& view) const;
private:
    template<int columns, int rows>
    void coverFace(const glm::vec3* points, int count, bool doubleSided, const glm::mat4& view);
    template<int columns, int rows>
    void coverSurface(const OcclusionSurface& surface, const glm::mat4& view);
    template<int columns, int rows>
    std::optional<OcclusionView> visibleRegion(const glm::mat4& projection, const glm::mat4& view) const;
    glm::vec2 scale_, pixelGuard_;
    float near_, limit_;
    static constexpr int maxColumns = 12, maxRows = 8;
    // A 1x1 grid proves that one face or connected surface covers the viewport.
    bool fullViewOnly_;
    std::array<float, maxRows * maxColumns> depths_{};
    std::vector<glm::dvec2> projected_;
};

} // namespace viewer
