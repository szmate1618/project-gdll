#include "map_layers.hpp"
#include "crop_layer.hpp"
#include "forest_layer.hpp"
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
    // Only the cut panels survive export. Match nearby, facing loose
    // ends once, avoiding junctions and parallel runs across a street.
    struct Joint { int degree = 0; glm::vec2 outward{}; };
    std::map<Point,Joint> joints;
    for (const auto& edge : layers.fences) {
        const auto d = glm::normalize(edge.b-edge.a);
        auto& a = joints[point(edge.a)];
        auto& b = joints[point(edge.b)];
        ++a.degree; a.outward = -d;
        ++b.degree; b.outward = d;
    }
    constexpr float maxGap = 8;
    for (auto i=joints.begin(); i!=joints.end(); ++i) {
        if (i->second.degree != 1) continue;
        auto best = joints.end();
        float nearest = maxGap;
        for (auto j=std::next(i); j!=joints.end() && j->first[0]-i->first[0]<=maxGap; ++j) {
            if (j->second.degree != 1) continue;
            const auto delta = xy(j->first)-xy(i->first);
            const float length = glm::length(delta);
            if (length<.6f || length>nearest || glm::dot(delta,i->second.outward)<.7f*length ||
                glm::dot(delta,j->second.outward)>-.7f*length) continue;
            best = j;
            nearest = length;
        }
        if (best!=joints.end()) {
            layers.openings.push_back((xy(i->first)+xy(best->first))*.5f);
            best->second.degree = 0;
        }
    }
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
                // Both triangles of a vertical panel project to the same segment.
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
