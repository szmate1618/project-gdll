#pragma once
#include "../map_layers.hpp"
#include "../map_view.hpp"
#include <RmlUi/Core.h>
#include <array>

namespace viewer {
class MapLayerRenderer {
public:
    void bind(Rml::ElementDocument& document, const MapLayers& data);
    void reset() { geometry_ = {}; density_ = 0; }
    bool satellite() const { return satellite_->HasAttribute("checked"); }
    void render(Rml::RenderManager& manager, const MapView& view, const MapView::ImageRegion& region, double density);
private:
    const MapLayers* layers_ = nullptr;
    Rml::Element* satellite_ = nullptr;
    std::array<Rml::Element*,4> controls_{};
    std::array<bool,4> visible_{};
    MapView::ImageRegion region_{};
    double density_ = 0;
    Rml::Geometry geometry_;
};
}
