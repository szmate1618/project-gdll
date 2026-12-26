#include "map_layers.hpp"
#include "crop_layer.hpp"
#include "forest_layer.hpp"
#include "fps_controller.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace viewer {
namespace {
using Point = std::array<float,2>;
using Edge = std::array<Point,2>;
using Edges = std::set<Edge>;
Point point(glm::vec2 p) { return {p.x,p.y}; }
glm::vec2 xy(Point p) { return {p[0],p[1]}; }

// Cancel shared tile and triangle edges regardless of winding.
void toggle(Edges& edges, Point a, Point b) {
    if (a == b) return;
    if (b < a) std::swap(a,b);
    auto [it, inserted] = edges.insert({a,b});
    if (!inserted) edges.erase(it);
}
MapBoundary boundary(const Edges& edges) {
    MapBoundary result;
    result.reserve(edges.size());
    for (const auto& e : edges) result.push_back({xy(e[0]),xy(e[1])});
    return result;
}
void polygon(Edges& edges, const ForestPolygon& polygon) {
    const auto ring = [&](const auto& points) {
        for (std::size_t i=1; i<points.size(); ++i) {
            const glm::vec2 a = points[i-1], b = points[i];
            toggle(edges,{a.x,-a.y},{b.x,-b.y});
        }
    };
    ring(polygon.exterior);
    for (const auto& hole : polygon.holes) ring(hole);
}
MapBoundary vegetation(const CropField& field) {
    Edges edges;
    for (const auto& cell : field.cells) polygon(edges,cell.footprint);
    // Scrub is published as individual roots. Outline occupied 8 m cells
    // using the same grid as the other fields.
    std::set<Point> occupied;
    for (const auto& plant : field.shrubs) {
        const auto p = glm::floor(glm::vec2(plant.root.x,plant.root.z)/float(cropCellMeters))*float(cropCellMeters);
        if (!occupied.insert(point(p)).second) continue;
        const auto q = p+float(cropCellMeters);
        for (Point corner : {Point{p.x,q.y},Point{q.x,p.y}}) {
            toggle(edges,point(p),corner);
            toggle(edges,corner,point(q));
        }
    }
    return boundary(edges);
}

void fences(MapLayers& layers, const Edges& panels) {
    layers.fences = boundary(panels);
    if (panels.empty()) return;
    // The exported mesh has no gate tags. Query every loose end against
    // nearby panels, including long runs whose ends are outside the search.
    std::map<Point,std::vector<glm::vec2>> neighbours;
    std::vector<VisibilityBounds> bounds;
    bounds.reserve(layers.fences.size());
    for (const auto& edge : layers.fences) {
        neighbours[point(edge.a)].push_back(edge.b);
        neighbours[point(edge.b)].push_back(edge.a);
        const glm::vec3 a(edge.a.x,0,edge.a.y), b(edge.b.x,0,edge.b.y);
        bounds.push_back({glm::min(a,b),glm::max(a,b)});
    }
    const VisibilityIndex index(bounds);
    constexpr float maxGap = 12;
    const float minimum = FPSConfig{}.minimumPassageWidth();
    std::vector<std::size_t> nearby;
    std::map<Point,float> widths;
    for (const auto& [key, adjacent] : neighbours) {
        if (adjacent.size()!=1) continue;
        const auto p = xy(key);
        const glm::vec3 center(p.x,0,p.y);
        index.query({center-maxGap,center+maxGap},nearby);
        const auto record = [&](glm::vec2 q) {
            const float width = glm::distance(p,q);
            // Allow millimetre rounding of exported world coordinates.
            if (width+.001f<minimum || width>maxGap) return;
            auto [it,inserted] = widths.emplace(point((p+q)*.5f),width);
            if (!inserted) it->second = std::min(it->second,width);
        };
        for (auto id : nearby) {
            const auto& edge = layers.fences[id];
            if (edge.a==p || edge.b==p) continue;
            // Keep every end pair, even if a closer panel also qualifies.
            for (auto q : {edge.a,edge.b}) {
                const auto& next = neighbours.at(point(q));
                if (next.size()==1) {
                    if (key<point(q)) record(q);
                } else {
                    // A projection can land exactly on a seam or bend. Only
                    // keep local minima, not every vertex along a straight run.
                    if (std::all_of(next.begin(),next.end(),[&](auto n) {
                        return glm::dot(p-q,n-q)<=0;
                    })) record(q);
                }
            }
            const auto d = edge.b-edge.a;
            const float t = glm::dot(p-edge.a,d)/glm::dot(d,d);
            if (t>0 && t<1) record(edge.a+t*d);
        }
    }
    // When markers overlap at town scale, show the narrowest gap first.
    std::vector<std::pair<float,Point>> ordered;
    for (const auto& [midpoint,width] : widths) ordered.emplace_back(width,midpoint);
    std::sort(ordered.begin(),ordered.end());
    for (const auto& gap : ordered) layers.openings.push_back(xy(gap.second));
}
}
MapLayers prepareMapLayers(const Model& model, const ForestLayer* forest, const CropLayout* crops) {
    MapLayers layers;
    if (forest) {
        // Large forests are split into adjacent placement tiles.
        Edges edges;
        for (const auto& patch : forest->patches) polygon(edges,patch.footprint);
        if (!edges.empty()) layers.forest.push_back(boundary(edges));
    }
    if (crops) for (const auto& field : crops->fields) layers.vegetation.push_back(vegetation(field));
    Edges water, panels;
    for (const auto& draw : model.draws) {
        if (!draw.fence && draw.name.rfind("water_surface_",0)!=0) continue;
        const auto& mesh = model.primitives.at(draw.primitive);
        const auto vertex = [&](std::size_t i) {
            const auto p = draw.transform*glm::vec4(mesh.vertices.at(mesh.indices[i]).position,1);
            return Point{p.x,p.z};
        };
        for (std::size_t i=0; i+2<mesh.indices.size(); i+=3) {
            const auto a=vertex(i), b=vertex(i+1), c=vertex(i+2);
            if (draw.fence) {
                // Only vertical panel faces project to a segment. Horizontal
                // handrail grips would create loose ends at every mesh vertex.
                if (a!=b && b!=c && c!=a) continue;
                auto [lo,hi] = std::minmax({a,b,c});
                if (lo!=hi) panels.insert({lo,hi});
            } else {
                toggle(water,a,b);
                toggle(water,b,c);
                toggle(water,c,a);
            }
        }
    }
    if (!water.empty()) layers.water.push_back(boundary(water));
    fences(layers,panels);
    return layers;
}
}
