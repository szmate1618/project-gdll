#include "map_markers.hpp"
#include <glm/gtc/constants.hpp>

namespace viewer {
namespace {
constexpr double mapTip = 13, mapTail = 7, mapHalfWidth = 7;
}

glm::dvec2 mapPlayerCenter(const MapView::Marker& marker, const MapView::ImageRegion& region, double scale) {
    // Only shift by the part of the rotated outline that would be clipped.
    const auto d = marker.direction, n = glm::dvec2(-d.y,d.x);
    const auto tip = d * mapTip, base = -d * mapTail, wing = glm::abs(n) * mapHalfWidth;
    const auto low = region.offset - glm::min(tip, base - wing) * scale;
    const auto high = region.offset + region.size - glm::max(tip, base + wing) * scale;
    return glm::clamp(marker.position, low, glm::max(low, high));
}

glm::dvec2 mapMarkCenter(glm::dvec2 position, const MapView::ImageRegion& region, double scale) {
    const auto margin = glm::min(glm::dvec2(9 * scale), region.size * .5);
    return glm::clamp(position, region.offset + margin, region.offset + region.size - margin);
}

void appendMapMarkers(Rml::Mesh& mesh, Rml::Element& element, const std::vector<MapPlayer>& players,
        const std::vector<MapMark>& marks, const std::vector<glm::dvec2>& checkpoints,
        const MapMarkerProjection& project,
        double scale, const MapView::ImageRegion* fullMap, std::uint64_t selected) {
    const bool minimap = !fullMap;
    const auto outline = Rml::Colourb(35,37,39).ToPremultiplied();
    const auto triangle = [&](glm::dvec2 a, glm::dvec2 b, glm::dvec2 c, Rml::ColourbPremultiplied color) {
        const int first = static_cast<int>(mesh.vertices.size());
        for (const auto p : {a,b,c}) mesh.vertices.push_back({{float(p.x),float(p.y)},color,{0,0}});
        for (int i = 0; i < 3; ++i) mesh.indices.push_back(first+i);
    };
    const auto stroke = [&](glm::dvec2 a, glm::dvec2 b, double width, Rml::ColourbPremultiplied color) {
        const auto d = glm::normalize(b-a), n = glm::dvec2(-d.y,d.x)*width*.5;
        triangle(a-n,b-n,b+n,color); triangle(a-n,b+n,a+n,color);
    };
    const auto checkpointColor = element.GetProperty<Rml::Colourb>("map-checkpoint-color").ToPremultiplied();
    for (const auto& checkpoint : checkpoints) {
        const auto marker = project(checkpoint, -90);
        // Course locations stay at their actual position; avoid piling up
        // distant checkpoints on the border used for offscreen players.
        if (!marker || marker->atEdge) continue;
        const auto p = marker->position;
        const double radius = (minimap ? 3 : 4)*scale;
        for (int i = 0; i < 20; ++i) {
            const double a = i*glm::two_pi<double>()/20, b = (i+1)*glm::two_pi<double>()/20;
            const glm::dvec2 da(std::cos(a),std::sin(a)), db(std::cos(b),std::sin(b));
            triangle(p,p+da*(radius+scale),p+db*(radius+scale),outline);
            triangle(p,p+da*radius,p+db*radius,checkpointColor);
        }
    }
    for (const auto& player : players) {
        const auto marker = project(player.position, player.yawDegrees);
        if (!marker) continue;
        const auto color = element.GetProperty<Rml::Colourb>(player.local ? "map-self-color" : "map-player-color").ToPremultiplied();
        const auto p = fullMap ? mapPlayerCenter(*marker, *fullMap, scale) : marker->position;
        const auto d = marker->direction, n = glm::dvec2(-d.y,d.x);
        if (minimap && marker->atEdge) {
            for (int i = 0; i < 16; ++i) {
                const double a = i*glm::two_pi<double>()/16, b = (i+1)*glm::two_pi<double>()/16;
                const glm::dvec2 da(std::cos(a),std::sin(a)), db(std::cos(b),std::sin(b));
                triangle(p,p+da*4.5*scale,p+db*4.5*scale,outline);
                triangle(p,p+da*3.*scale,p+db*3.*scale,color);
            }
        } else {
            const double radius = (minimap ? .6 : 1)*scale;
            const auto base = p-d*mapTail*radius, wing = n*mapHalfWidth*radius;
            triangle(p+d*(minimap ? 11. : mapTip)*radius,base+wing,base-wing,outline);
            triangle(p+d*(minimap ? 8. : 10.)*radius,p-d*5.*radius+n*4.5*radius,p-d*5.*radius-n*4.5*radius,color);
            if (!minimap && marker->atEdge)
                triangle(p+d*4.*scale,p-d*3.*scale+n*2.*scale,p-d*3.*scale-n*2.*scale,outline);
        }
    }
    for (const auto& mark : marks) {
        const auto marker = project({mark.position.x, mark.position.z}, -90);
        if (!marker) continue;
        const auto p = fullMap ? mapMarkCenter(marker->position, *fullMap, scale) : marker->position;
        const auto color = element.GetProperty<Rml::Colourb>(mark.id == selected ? "map-selected-mark-color" : "map-mark-color").ToPremultiplied();
        const double radius = (minimap ? 4 : 7)*scale;
        for (const auto d : {glm::dvec2(radius,radius), glm::dvec2(radius,-radius)}) {
            stroke(p-d,p+d,5*scale,outline); stroke(p-d,p+d,2*scale,color);
        }
    }
}
}
