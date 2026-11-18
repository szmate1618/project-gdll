#pragma once

#include "indoor_portal_builder.hpp"
#include <string>

namespace viewer {
class FloorplanLayer;
enum class CameraOcclusionMode { General, Indoor, IndoorFullView, IndoorPortals };
inline constexpr auto defaultCameraOcclusionMode = CameraOcclusionMode::IndoorPortals;

class CameraOcclusion {
public:
    // The immutable scene must outlive this camera visibility cache.
    explicit CameraOcclusion(const Model& scene, CameraOcclusionMode mode = defaultCameraOcclusionMode)
        : scene_(scene), mode_(mode) {}
    virtual ~CameraOcclusion() = default;
    virtual const std::optional<OcclusionView>& evaluate(const ModelVisibility& visibility, const FloorplanLayer* floors,
        glm::vec3 eye, const glm::mat4& view, const glm::mat4& projection, int width, int height, float cacheDistance);
private:
    struct Face { std::array<glm::vec3,4> points; int count; };
    struct Surface {
        std::size_t source; bool doubleSided;
        VisibilityBounds bounds;
        std::vector<Face> faces;
        std::vector<OcclusionSurface> panels;
    };
    void collectPanels(Surface& surface) const;
    void append(const Model& model, std::size_t draw, std::size_t source, const VisibilityBounds& region);
    const Model& scene_;
    CameraOcclusionMode mode_;
    std::vector<Surface> surfaces_;
    std::vector<std::size_t> candidates_;
    const FloorplanLayer* floors_ = nullptr;
    std::uint64_t revision_ = 0;
    std::string building_;
    glm::vec3 anchor_{0}, previousEye_{0};
    glm::mat4 previousView_{0}, previousProjection_{0};
    glm::ivec2 size_{0};
    float cacheDistance_ = -1;
    bool prepared_ = false, portalBuildAttempted_ = false;
    std::optional<BuildingPortals> portals_;
    std::optional<OcclusionView> result_;
};
} // namespace viewer
