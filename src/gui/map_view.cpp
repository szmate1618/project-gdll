#include "gui/map_view.hpp"
#include "gui/map_layers.hpp"
#include "gui/hud.hpp"
#include "map_markers.hpp"
#include "gui/hud_render_interface.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace viewer {
namespace {
std::string distanceLabel(double meters) {
    std::ostringstream text;
    if (meters < 1000) text << std::lround(meters) << " m";
    else text << std::fixed << std::setprecision(2) << meters / 1000 << " km";
    return text.str();
}
void text(Rml::Element& element, const std::string& value) {
    const auto encoded = Rml::StringUtilities::EncodeRml(value);
    if (element.GetInnerRML() != encoded) element.SetInnerRML(encoded);
}
bool inside(glm::dvec2 point, glm::dvec2 low, glm::dvec2 high) {
    return point.x >= low.x && point.y >= low.y && point.x <= high.x && point.y <= high.y;
}
bool hit(Rml::Element& element, glm::dvec2 point) {
    const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border), size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return inside(point, {offset.x, offset.y}, {offset.x + size.x, offset.y + size.y});
}
class MapElement final : public Rml::Element {
public:
    explicit MapElement(const Rml::String& tag) : Rml::Element(tag) {}
    MapView* view = nullptr;
    MapLayerRenderer layers;
    HudRenderInterface* renderer = nullptr;
    const std::vector<MapPlayer>* players = nullptr;
    const std::vector<MapMark>* marks = nullptr;
    const std::vector<MapObjective>* objectives = nullptr;
    const std::vector<glm::dvec2>* road = nullptr;
    const std::vector<glm::dvec2>* checkpoints = nullptr;
    const std::uint64_t* selected = nullptr;
protected:
    void OnRender() override {
        if (!view || !renderer) return;
        const auto region = view->imageRegion();
        if (!region) return;
        const auto rml = [](glm::dvec2 p) { return Rml::Vector2f(float(p.x), float(p.y)); };
        if (layers.satellite()) renderer->drawSatelliteMap(rml(region->offset), rml(region->size), glm::vec2(region->uvOrigin), glm::vec2(region->uvExtent));
        const double scale = GetContext()->GetDensityIndependentPixelRatio();
        layers.render(*GetRenderManager(), *view, *region, scale);
        const auto low = region->offset, high = low + region->size;
        Rml::Mesh mesh;
        const auto route = GetProperty<Rml::Colourb>("map-line-color").ToPremultiplied();
        const auto outline = Rml::Colourb(35, 37, 39).ToPremultiplied();
        const auto triangle = [&](glm::dvec2 a, glm::dvec2 b, glm::dvec2 c, Rml::ColourbPremultiplied color) {
            const int first = static_cast<int>(mesh.vertices.size());
            for (const auto p : {a, b, c}) mesh.vertices.push_back({rml(p), color, {0, 0}});
            for (int i = 0; i < 3; ++i) mesh.indices.push_back(first + i);
        };
        const auto stroke = [&](glm::dvec2 a, glm::dvec2 b, double width, Rml::ColourbPremultiplied color) {
            const double length = glm::length(b - a);
            if (length < .001) return;
            const auto d = (b - a) / length, n = glm::dvec2(-d.y, d.x) * width * .5;
            triangle(a-n, b-n, b+n, color); triangle(a-n, b+n, a+n, color);
        };
        const auto line = [&](glm::dvec2 a, glm::dvec2 b, bool dashed, Rml::ColourbPremultiplied color) {
            // Clip before tessellating: zoomed/offscreen route points must not
            // draw over the surrounding HUD or create huge dashed meshes.
            const auto d = b-a;
            double start = 0, end = 1;
            const double inset = 3 * scale;
            for (int axis = 0; axis < 2; ++axis) {
                if (std::abs(d[axis]) < 1e-12) { if (a[axis] < low[axis]+inset || a[axis] > high[axis]-inset) return; }
                else {
                    const double t0 = (low[axis]+inset-a[axis])/d[axis], t1 = (high[axis]-inset-a[axis])/d[axis];
                    start = std::max(start, std::min(t0,t1)); end = std::min(end, std::max(t0,t1));
                }
            }
            if (start >= end) return;
            b = a+d*end; a += d*start;
            const double length = glm::length(b-a);
            const auto direction = (b-a)/length;
            for (double t = 0; t < length; t += dashed ? 12*scale : length) {
                const auto begin = a+direction*t, finish = a+direction*std::min(length, dashed ? t+7*scale : length);
                stroke(begin, finish, 5*scale, outline); stroke(begin, finish, 2.5*scale, color);
            }
        };
        const auto green = Rml::Colourb(99,222,184).ToPremultiplied();
        if (road) for (std::size_t i=1; i<road->size(); ++i)
            line(view->screenAt((*road)[i-1]),view->screenAt((*road)[i]),true,green);
        if (objectives) for (const auto& mark : *objectives) {
            const glm::dvec2 center(mark.position.x,mark.position.z);
            const auto p=view->screenAt(center);
            if (mark.radius>0) {
                const double r=glm::length(view->screenAt(center+glm::dvec2(mark.radius,0))-p);
                const auto edge=[&](int i) {
                    const double a=i*glm::two_pi<double>()/40;
                    return p+glm::dvec2(std::cos(a),std::sin(a))*r;
                };
                for (int i=0; i<40; ++i) line(edge(i),edge(i+1),false,route);
            }
            // An extraction point on a narrow level can be only two pixels
            // inside the image. Keep the diamond visible up to the edge.
            if (!inside(p,low,high)) continue;
            const auto dx=glm::dvec2(4*scale,0),dy=glm::dvec2(0,4*scale);
            triangle(p-dx,p-dy,p+dx,green);
            triangle(p-dx,p+dx,p+dy,green);
        }
        const auto& points = view->points();
        for (std::size_t i = 1; i < points.size(); ++i) line(view->screenAt(points[i-1]), view->screenAt(points[i]), false, route);
        if (const auto preview = view->preview()) line(view->screenAt(points.back()), view->screenAt(*preview), true, route);
        if (players && marks && checkpoints) appendMapMarkers(mesh, *this, *players, *marks, *checkpoints, [&](glm::dvec2 world, double yaw) {
            return view->marker(world, yaw);
        }, scale, &*region, selected ? *selected : 0);
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto p = view->screenAt(points[i]);
            const bool last = view->measuring() && i+1 == points.size() && points.size() >= 2;
            const double radius = (last ? (view->finishing() ? 9 : 7) : 5)*scale;
            if (!inside(p, low+radius, high-radius)) continue;
            for (int step = 0; step < 20; ++step) {
                const double a = step*glm::two_pi<double>()/20, b = (step+1)*glm::two_pi<double>()/20;
                const glm::dvec2 da(std::cos(a),std::sin(a)), db(std::cos(b),std::sin(b));
                triangle(p, p+da*radius, p+db*radius, outline);
                triangle(p, p+da*(radius-2*scale), p+db*(radius-2*scale), route);
            }
        }
        if (!mesh.indices.empty()) {
            auto geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
            geometry.Render({0, 0});
        }
    }
};
}
void registerMapViewElement() {
    for (const auto* name : {"map-line-color", "map-self-color", "map-player-color", "map-mark-color", "map-selected-mark-color", "map-checkpoint-color"})
        Rml::StyleSheetSpecification::RegisterProperty(name, "white", false).AddParser("color");
    static Rml::ElementInstancerGeneric<MapElement> instancer;
    Rml::Factory::RegisterElementInstancer("satellite-map", &instancer);
}
MapViewUi::MapViewUi(Rml::ElementDocument& document, HudRenderInterface& renderer, const MapLayers& layers) : document_(document) {
    auto* map = dynamic_cast<MapElement*>(document.GetElementById("satellite-overview"));
    total_ = document.GetElementById("map-total"); hint_ = document.GetElementById("map-hint");
    if (!map || !total_ || !hint_) throw std::runtime_error("Incomplete map view layout");
    map->layers.bind(document,layers);
    map->road = &route_; map->objectives = &objectives_;
    map_ = map; map->view = &view_; map->renderer = &renderer; map->players = &players_; map->marks = &marks_; map->checkpoints = &checkpoints_; map->selected = &selectedMark_;
}
void MapViewUi::setSource(const std::optional<MinimapSource>& source) {
    view_.setSource(source);
    static_cast<MapElement*>(map_)->layers.reset();
}
void MapViewUi::process(const std::vector<HudPointerEvent>& events, int width, int height,
                       const PresentationViewport& presentation, const HudState& state) {
    const auto offset = map_->GetAbsoluteOffset(Rml::BoxArea::Content), size = map_->GetBox().GetSize(Rml::BoxArea::Content);
    const double density = document_.GetContext()->GetDensityIndependentPixelRatio();
    view_.setViewport({offset.x,offset.y}, {size.x,size.y}, density);
    if (centerOnOpen_ && state.showLocalMapPlayer) {
        view_.centerOn({state.position.x, state.position.z}); centerOnOpen_ = false;
    }
    const auto pointer = [&] { return glm::dvec2(presentation.scenePointer(normalizedPointer_.x,normalizedPointer_.y,width,height)); };
    view_.move(pointer());
    marks_ = state.mapMarks;
    objectives_ = state.mapObjectives;
    route_ = state.mapRoute;
    checkpoints_ = state.raceCheckpoints;
    if (std::none_of(marks_.begin(), marks_.end(), [&](const auto& mark) { return mark.id == selectedMark_; })) selectedMark_ = 0;
    players_ = state.mapPlayers;
    if (state.showLocalMapPlayer) players_.push_back({{state.position.x,state.position.z},state.vehicleMapHeading.value_or(state.yawDegrees),"YOU",true});
    constexpr std::array<const char*,5> controls{"map-measure", "map-clear", "map-center", "map-from-me", "map-delete-mark"};
    for (const auto& event : events) {
        switch (event.action) {
        case HudPointerAction::Move: normalizedPointer_ = {event.x,event.y}; view_.move(pointer()); break;
        case HudPointerAction::Press:
            pressedControl_.clear();
            for (const auto* id : controls) if (hit(*document_.GetElementById(id),pointer())) { pressedControl_ = id; break; }
            if (pressedControl_.empty()) {
                if (!view_.measuring()) for (const auto& mark : marks_) {
                    if (!mark.player) continue;
                    const auto marker = view_.marker({mark.position.x,mark.position.z}, -90);
                    if (marker && glm::distance(mapMarkCenter(marker->position, *view_.imageRegion(), density), pointer()) <= 14*density) {
                        selectedMark_ = mark.id; pressedControl_ = "mark"; break;
                    }
                }
                if (pressedControl_.empty()) view_.press();
            }
            break;
        case HudPointerAction::Release:
            if (pressedControl_.empty()) view_.release();
            else if (pressedControl_ != "mark" && hit(*document_.GetElementById(pressedControl_),pointer())) {
                if (pressedControl_ == "map-delete-mark" && selectedMark_) removal_ = selectedMark_;
                else if (pressedControl_ == "map-measure") view_.beginMeasurement();
                else if (pressedControl_ == "map-clear") view_.clearMeasurement();
                else if (state.showLocalMapPlayer) {
                    const glm::dvec2 position{state.position.x,state.position.z};
                    view_.centerOn(position);
                    if (pressedControl_ == "map-from-me") view_.beginMeasurement(position);
                }
            }
            pressedControl_.clear(); break;
        case HudPointerAction::RightPress:
            if (hit(*map_,pointer())) view_.undo();
            pressedControl_.clear(); break;
        case HudPointerAction::Cancel: cancel(); break;
        case HudPointerAction::Wheel: view_.zoomAt(pointer(),event.x); break;
        case HudPointerAction::Shortcut: break;
        }
    }
    document_.GetElementById("map-delete-mark")->SetPseudoClass("disabled", !selectedMark_);
    text(*document_.GetElementById("map-mark-selection"), selectedMark_ ? "MARK SELECTED" : "Click an X to select a mark");
    text(*document_.GetElementById("map-measure"), view_.points().empty() ? "MEASURE" : "NEW MEASUREMENT");
    document_.GetElementById("map-measure")->SetClass("active", view_.measuring());
    text(*total_, view_.points().empty() ? "HORIZONTAL DISTANCE" : "TOTAL: " + distanceLabel(view_.distance()));
    std::string previewTotal;
    if (const auto preview = view_.preview())
        previewTotal = "WITH PREVIEW: " + distanceLabel(view_.distance()+glm::length(*preview-view_.points().back()));
    text(*document_.GetElementById("map-preview-total"),previewTotal);
    text(*hint_, view_.finishing() ? "Click the last point to finish" : view_.measuring() ?
        "Click: add point   |   Last point: finish   |   Right-click: undo   |   Drag: pan   |   Wheel: zoom" :
        "Drag: pan   |   Wheel: zoom   |   Measure: draw a line   |   Drag a finished point to adjust");
    updateLabels();
    // A single small tooltip identifies players without filling the map with names.
    auto* tooltip = document_.GetElementById("map-player-label");
    std::string hovered;
    for (const auto& player : players_) if (const auto marker = view_.marker(player.position,player.yawDegrees))
        if (glm::distance(mapPlayerCenter(*marker, *view_.imageRegion(), density), pointer()) < 15*density)
            hovered = player.label + (marker->atEdge ? " (OFFSCREEN)" : "");
    for (const auto& location : objectives_) {
        const auto p=view_.screenAt({location.position.x,location.position.z});
        if (glm::distance(p,pointer())<10*density) hovered=location.label;
    }
    text(*tooltip, hovered);
}
void MapViewUi::updateLabels() {
    const auto region = view_.imageRegion();
    const auto offset = map_->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto size = map_->GetBox().GetSize(Rml::BoxArea::Content);
    const double density = document_.GetContext()->GetDensityIndependentPixelRatio();
    std::size_t used = 0;
    std::vector<glm::dvec4> occupied;
    const auto label = [&](glm::dvec2 p, const std::string& value, double width, bool objective=false) {
        if (!region) return;
        const double w = width*density, h = 18*density;
        const auto low = objective ? glm::dvec2(offset.x,offset.y) : region->offset;
        const auto high = low + (objective ? glm::dvec2(size.x,size.y) : region->size);
        if (!inside(p, low+glm::dvec2(w*.5,0), high-glm::dvec2(w*.5,h))) return;
        const glm::dvec4 rect{p.x-w*.5,p.y,p.x+w*.5,p.y+h};
        for (const auto& other : occupied) if (rect.x < other.z && rect.z > other.x && rect.y < other.w && rect.w > other.y) return;
        occupied.push_back(rect);
        if (used == labels_.size()) {
            auto element = document_.CreateElement("div"); element->SetClassNames("map-distance-label");
            labels_.push_back(map_->AppendChild(std::move(element)));
        }
        auto& element = *labels_[used++];
        text(element,value); element.SetProperty("display","block");
        element.SetProperty(Rml::PropertyId::Left,Rml::Property(float(rect.x-offset.x),Rml::Unit::PX));
        element.SetProperty(Rml::PropertyId::Top,Rml::Property(float(rect.y-offset.y),Rml::Unit::PX));
        element.SetProperty(Rml::PropertyId::Width,Rml::Property(float(w),Rml::Unit::PX));
    };
    const auto& points = view_.points();
    // Let edge objectives use the empty space beside a tall map. Only
    // label visible points, including when zoom crops the map horizontally.
    for (const auto& location : objectives_) {
        const auto p=view_.screenAt({location.position.x,location.position.z});
        if (!region || !inside(p,region->offset,region->offset+region->size)) continue;
        const double width=16.+location.label.size()*6.5;
        const double half=width*density*.5;
        if (2*half>size.x) continue;
        const auto before=used;
        const double left=p.x-region->offset.x, right=region->size.x-left;
        if (std::min(left,right)<half) {
            const auto x=p.x+(left<right ? -1 : 1)*(half+8*density);
            for (double dy : {-9.,-29.,11.}) {
                label({x,p.y+dy*density},location.label,width,true);
                if (used!=before) break;
            }
        }
        const auto x=std::clamp(p.x,offset.x+half,offset.x+size.x-half);
        for (double offsetY : {12.,-30.,32.,-50.}) {
            if (used!=before) break;
            label({x,p.y+offsetY*density},location.label,width,true);
        }
    }
    // Point identities get priority over optional segment lengths.
    for (std::size_t i = 0; i < points.size(); ++i) label(view_.screenAt(points[i])+glm::dvec2(0,10*density),std::to_string(i+1),24);
    for (std::size_t i = 1; i < points.size(); ++i)
        label((view_.screenAt(points[i-1])+view_.screenAt(points[i]))*.5-glm::dvec2(0,22*density),distanceLabel(glm::length(points[i]-points[i-1])),76);
    for (; used < labels_.size(); ++used) labels_[used]->SetProperty("display","none");
}
} // namespace viewer
