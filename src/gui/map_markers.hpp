#pragma once
#include "../map_view.hpp"
#include "map_mark.hpp"
#include <RmlUi/Core.h>
#include <functional>

namespace viewer {
using MapMarkerProjection = std::function<std::optional<MapView::Marker>(glm::dvec2, double)>;
// Keep the full-map symbols inside the image. Hit testing uses the same centers.
glm::dvec2 mapPlayerCenter(const MapView::Marker& marker, const MapView::ImageRegion& region, double scale);
glm::dvec2 mapMarkCenter(glm::dvec2 position, const MapView::ImageRegion& region, double scale);
// All vertices are absolute framebuffer pixels. Border players become dots on
// the minimap (no full-map region). Persistent marks remain X symbols on both.
void appendMapMarkers(Rml::Mesh& mesh, Rml::Element& element, const std::vector<MapPlayer>& players,
    const std::vector<MapMark>& marks, const std::vector<glm::dvec2>& checkpoints,
    const MapMarkerProjection& project,
    double scale, const MapView::ImageRegion* fullMap = nullptr, std::uint64_t selected = 0);
}
