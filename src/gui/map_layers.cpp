#include "gui/map_layers.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace viewer {
namespace {
using Vec = glm::dvec2;
struct Overlay {
    const MapView& view;
    Vec low, high;
    double density;
    Rml::Mesh mesh;
    std::vector<std::vector<double>> rows;

    void quad(Vec a, Vec b, Vec c, Vec d, Rml::Colourb color) {
        const int base = int(mesh.vertices.size());
        for (auto p : {a,b,c,d})
            mesh.vertices.push_back({{float(p.x),float(p.y)},color.ToPremultiplied(),{0,0}});
        for (int i : {0,1,2,0,2,3}) mesh.indices.push_back(base+i);
    }
    void stroke(Vec a, Vec b, double width, Rml::Colourb color) {
        const Vec d = b-a;
        const double length = glm::length(d);
        if (length<.001) return;
        const Vec n = Vec(-d.y,d.x)*(width*.5/length);
        double start = 0, end = 1;
        for (int axis : {0,1}) {
            const double lo = low[axis]+std::abs(n[axis]), hi = high[axis]-std::abs(n[axis]);
            if (std::abs(d[axis])<1e-10) {
                if (a[axis]<lo || a[axis]>hi) return;
            } else {
                const double t0 = (lo-a[axis])/d[axis], t1 = (hi-a[axis])/d[axis];
                start = std::max(start,std::min(t0,t1));
                end = std::min(end,std::max(t0,t1));
            }
        }
        if (start>=end) return;
        b = a+d*end;
        a += d*start;
        quad(a-n,b-n,b+n,a+n,color);
    }

    void areas(const std::vector<MapBoundary>& areas, Rml::Colourb color) {
        // Pair crossings at pixel centres. This preserves holes and concavity
        // even when the viewport is entirely inside a much larger polygon.
        const int top = int(std::ceil(low.y-.5));
        rows.resize(int(std::ceil(high.y-.5))-top);
        color.alpha = 97;
        for (const auto& area : areas) {
            int first = int(rows.size()), last = 0;
            for (const auto& edge : area) {
                auto a = view.screenAt(edge.a), b = view.screenAt(edge.b);
                if (a.y>b.y) std::swap(a,b);
                const int from = std::max(0,int(std::ceil(a.y-.5))-top);
                const int to = std::min(int(rows.size()),int(std::ceil(b.y-.5))-top);
                if (from>=to) continue;
                first = std::min(first,from);
                last = std::max(last,to);
                for (int i=from; i<to; ++i)
                    rows[i].push_back(a.x+(top+i+.5-a.y)*(b.x-a.x)/(b.y-a.y));
            }
            for (int i=first; i<last; ++i) {
                auto& row = rows[i];
                std::sort(row.begin(),row.end());
                for (std::size_t j=1; j<row.size(); j+=2) {
                    const double x = std::max(low.x,row[j-1]), end = std::min(high.x,row[j]), y = top+i;
                    if (end>x) quad({x,y},{end,y},{end,y+1},{x,y+1},color);
                }
                row.clear();
            }
        }
        color.alpha = 213;
        for (const auto& area : areas) for (const auto& edge : area)
            stroke(view.screenAt(edge.a),view.screenAt(edge.b),1.6*density,color);
    }
    void fences(const MapLayers& layers, Rml::Colourb color) {
        color.alpha = 230;
        for (const auto& edge : layers.fences)
            stroke(view.screenAt(edge.a),view.screenAt(edge.b),2*density,color);
        const auto diamond = [&](Vec p, double radius, Rml::Colourb fill) {
            const Vec x(radius,0), y(0,radius);
            quad(p-y,p+x,p+y,p-x,fill);
        };
        // Keep nearby openings distinguishable when fitting a whole town.
        const double pixelsPerMetre = glm::length(view.screenAt({1,0})-view.screenAt({0,0}));
        const double r = std::clamp(4*pixelsPerMetre,2.5*density,5*density);
        // Merge only in screen space. At close zoom retain every candidate.
        const bool merge = view.zoom()<16;
        const double spacing = 2*r;
        const int columns = int((high.x-low.x)/spacing)+1;
        const int rows = int((high.y-low.y)/spacing)+1;
        std::vector<std::optional<Vec>> occupied(merge ? columns*rows : 0);
        for (auto opening : layers.openings) {
            const auto p = view.screenAt(opening);
            if (p.x<low.x+r || p.y<low.y+r || p.x>high.x-r || p.y>high.y-r) continue;
            if (merge) {
                const glm::ivec2 cell((p-low)/spacing);
                auto& slot = occupied[cell.y*columns+cell.x];
                if (slot) continue;
                bool covered = false;
                for (int y=std::max(0,cell.y-1); y<=std::min(rows-1,cell.y+1); ++y)
                    for (int x=std::max(0,cell.x-1); x<=std::min(columns-1,cell.x+1); ++x) {
                        const auto& other = occupied[y*columns+x];
                        if (other && glm::distance(p,*other)<spacing) covered = true;
                    }
                if (covered) continue;
                slot = p;
            }
            diamond(p,r,{35,37,39});
            diamond(p,.68*r,{255,241,189});
        }
    }
};
}
void MapLayerRenderer::bind(Rml::ElementDocument& document, const MapLayers& data) {
    layers_ = &data;
    const auto control = [&](const char* id) {
        auto* input = document.GetElementById(id);
        if (!input) throw std::runtime_error(std::string("Missing map checkbox ")+id);
        return input;
    };
    satellite_ = control("layer-satellite");
    controls_ = {control("layer-forest"),control("layer-vegetation"),control("layer-water"),control("layer-fences")};
}
void MapLayerRenderer::render(Rml::RenderManager& manager, const MapView& view,
                              const MapView::ImageRegion& region, double density) {
    std::array<bool,4> visible{};
    for (std::size_t i=0; i<visible.size(); ++i) visible[i] = controls_[i]->HasAttribute("checked");
    if (visible == std::array<bool,4>{}) return;
    if (visible!=visible_ || density!=density_ || region.offset!=region_.offset ||
        region.size!=region_.size || region.uvOrigin!=region_.uvOrigin || region.uvExtent!=region_.uvExtent) {
        visible_ = visible;
        region_ = region;
        density_ = density;
        Overlay overlay{view,region.offset,region.offset+region.size,density,{},{}};
        const auto color = [&](int i) { return controls_[i]->GetProperty<Rml::Colourb>("border-top-color"); };
        if (visible[0]) overlay.areas(layers_->forest,color(0));
        if (visible[1]) overlay.areas(layers_->vegetation,color(1));
        if (visible[2]) overlay.areas(layers_->water,color(2));
        if (visible[3]) overlay.fences(*layers_,color(3));
        geometry_ = {};
        if (!overlay.mesh.indices.empty()) geometry_ = manager.MakeGeometry(std::move(overlay.mesh));
    }
    if (geometry_) geometry_.Render({0,0});
}
}
