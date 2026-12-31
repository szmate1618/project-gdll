#pragma once
#include "zombie_navmesh.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace test_navmesh {
inline viewer::navmesh_path::Mesh fromRings(std::vector<viewer::navmesh_path::Point> vertices,
                                           const std::vector<std::vector<std::uint32_t>>& rings) {
    using namespace viewer::navmesh_path;
    using EdgeKey = std::pair<std::uint32_t, std::uint32_t>;
    std::map<EdgeKey, std::pair<std::uint32_t, std::uint32_t>> shared;
    std::vector<Polygon> polygons;
    std::vector<Edge> edges;
    for (std::uint32_t polygonId = 0; polygonId < rings.size(); ++polygonId) {
        const auto& ring = rings[polygonId];
        polygons.push_back({std::uint32_t(edges.size()), std::uint32_t(ring.size())});
        for (std::uint32_t edge = 0; edge < ring.size(); ++edge) {
            const auto a = ring[edge], b = ring[(edge + 1) % ring.size()];
            const auto edgeId = std::uint32_t(edges.size());
            edges.push_back({a});
            const EdgeKey key{std::min(a, b), std::max(a, b)};
            const auto old = shared.find(key);
            if (old == shared.end()) shared.emplace(key, std::make_pair(polygonId, edgeId));
            else {
                edges[edgeId].neighbor = old->second.first;
                edges[old->second.second].neighbor = polygonId;
                shared.erase(old);
            }
        }
    }
    return Mesh(std::move(vertices), std::move(polygons), std::move(edges));
}

inline viewer::navmesh_path::Mesh splitQuad(std::vector<viewer::navmesh_path::Point> vertices) {
    return fromRings(std::move(vertices), {{0,1,2}, {0,2,3}});
}

inline viewer::navmesh_path::Mesh grid(unsigned width, unsigned height,
    const std::set<std::pair<unsigned,unsigned>>& holes, bool split) {
    std::vector<viewer::navmesh_path::Point> points;
    std::vector<std::vector<std::uint32_t>> rings;
    for (unsigned z = 0; z <= height; ++z) for (unsigned x = 0; x <= width; ++x)
        points.push_back({double(x), double(z)});
    for (unsigned z = 0; z < height; ++z) for (unsigned x = 0; x < width; ++x) {
        if (holes.count({x,z})) continue;
        const auto a = z*(width+1)+x, b = a+1, c = a+width+2, d = a+width+1;
        if (split) {
            rings.push_back({a,b,c});
            rings.push_back({a,c,d});
        } else rings.push_back({a,b,c,d});
    }
    return fromRings(std::move(points), rings);
}

inline viewer::navmesh_path::Mesh squares(unsigned width, unsigned height,
    const std::set<std::pair<unsigned,unsigned>>& holes = {}) {
    return grid(width, height, holes, true);
}

inline viewer::navmesh_path::Mesh convexSquares(unsigned width, unsigned height,
    const std::set<std::pair<unsigned,unsigned>>& holes = {}) {
    return grid(width, height, holes, false);
}
} // namespace test_navmesh
