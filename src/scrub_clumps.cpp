#include "scrub_clumps.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace viewer {
namespace {
constexpr int sides = 8;
glm::vec2 xz(const ScrubPlant& shrub) { return {shrub.root.x,shrub.root.z}; }

// The atlas is four metres across at unit scale. Require more than
// touching tips and never follow a chain of overlaps across a clearing.
bool overlaps(const ScrubPlant& a, const ScrubPlant& b) {
    const auto offset = xz(a)-xz(b);
    const float limit = 1.74f*(a.scale+b.scale);
    return glm::dot(offset,offset) < limit*limit;
}

bool appendVolume(const ScrubPlant& center, const std::vector<const ScrubPlant*>& group,
                  const ForestGround& ground, Primitive& mesh) {
    // One low, closed-to-ground mound. World-space UVs maintain leaf
    // scale on long spokes and across adjoining volumes.
    const auto vertex = [](glm::vec2 p, float y, float light) {
        return Vertex{{p.x,y,p.y},{0,1,0},p/14.f,{light,light,light,1}};
    };
    std::array<Vertex, sides+1> vertices;
    vertices.back() = vertex(xz(center),center.root.y+center.height,.92f);
    ForestPolygon footprint;
    footprint.exterior.reserve(sides+1);
    const float radius = 2.f*center.scale;
    for (int i=0; i<sides; ++i) {
        const float angle = center.angle + i*(6.28318530718f/sides);
        const glm::vec2 dir(std::cos(angle),-std::sin(angle));
        // Extend this spoke only through a crown that touches the central
        // crown on the spoke. Empty sectors stay indented.
        float reach = radius;
        for (const auto* shrub : group) {
            const auto offset = xz(*shrub)-xz(center);
            const float along = glm::dot(offset,dir);
            const float chord2 = 4.f*shrub->scale*shrub->scale-glm::dot(offset,offset)+along*along;
            if (chord2<=0) continue;
            const float chord = std::sqrt(chord2);
            if (along-chord<=radius) reach = std::max(reach,along+chord);
        }
        const glm::vec2 edge = xz(center)+dir*reach;
        const auto y = ground({edge.x,-edge.y});
        if (!y) return false;
        vertices[i] = vertex(edge,*y-.035f,.39f);
        footprint.exterior.push_back({edge.x,-edge.y});
    }
    // A small neighbour can fall between spokes. Keep the cards unless
    // the actual triangles cover every root the volume would replace.
    footprint.exterior.push_back(footprint.exterior.front());
    for (const auto* shrub : group)
        if (!forestContains(footprint,{shrub->root.x,-shrub->root.z})) return false;
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(),vertices.begin(),vertices.end());
    for (int i=0; i<sides; ++i)
        mesh.indices.insert(mesh.indices.end(),{first+i,first+(i+1)%sides,first+sides});
    return true;
}
} // namespace

ScrubClumps appendScrubClumps(const std::vector<ScrubPlant>& shrubs, const ForestGround& ground,
                             Primitive& mesh, std::vector<glm::vec4>& anchors) {
    // Work once at upload within the existing 64 m visibility blocks.
    ScrubClumps result;
    result.merged.resize(shrubs.size());
    std::vector<std::vector<std::size_t>> neighbours(shrubs.size());
    for (std::size_t i=0; i<shrubs.size(); ++i)
        for (std::size_t j=0; j<i; ++j)
            if (overlaps(shrubs[i],shrubs[j])) {
                neighbours[i].push_back(j);
                neighbours[j].push_back(i);
            }
    std::vector<std::size_t> order(shrubs.size());
    std::iota(order.begin(),order.end(),0);
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b) {
        return neighbours[a].size()>neighbours[b].size();
    });
    std::vector<const ScrubPlant*> group;
    for (const auto i : order) {
        if (result.merged[i]) continue;
        group.clear();
        for (const auto j : neighbours[i])
            if (!result.merged[j]) group.push_back(&shrubs[j]);
        if (group.size()<2 || !appendVolume(shrubs[i],group,ground,mesh)) continue;
        anchors.insert(anchors.end(),sides,glm::vec4(shrubs[i].center(),0));
        anchors.emplace_back(shrubs[i].center(),shrubs[i].height);
        result.merged[i] = true;
        for (const auto j : neighbours[i]) result.merged[j] = true;
        ++result.count;
    }
    return result;
}
} // namespace viewer
