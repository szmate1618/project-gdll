#include "renderer.hpp"
#include "occlusion_tiles.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {

void Renderer::recordWaterFace(std::size_t source, const Primitive& mesh, const DrawGPU& draw) {
    const auto& surface = material(model_, mesh.material);
    if (surface.alphaMode != "OPAQUE") return;
    // One real triangle per batch keeps the visibility check cheap. Its bounds
    // alone could span dry land, an island or a long, narrow creek.
    float largest = 0.f;
    WaterFace face{{}, surface.doubleSided};
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        std::array<glm::vec3, 3> points;
        for (std::size_t j = 0; j < points.size(); ++j)
            points[j] = draw.transform * glm::vec4(mesh.vertices[mesh.indices[i + j]].position, 1.f);
        const float area = std::abs(glm::cross(points[1] - points[0], points[2] - points[0]).y);
        if (area > largest) {
            largest = area;
            face.points = points;
        }
    }
    if (largest > 0.f) {
        if (draw.mirrored) std::swap(face.points[1], face.points[2]);
        waterFaces_.emplace(source, face);
    }
}

bool Renderer::shouldDeferTerrain(const glm::mat4& view, const glm::mat4& projection,
                                  const OcclusionView* occlusion) const {
    if (deferredTerrainOverride_) return *deferredTerrainOverride_;
    if (occlusion || !groundDetailEnabled_ || waterFaces_.empty()) return false;
    auto draw = std::lower_bound(opaqueScene_.begin(), opaqueScene_.end(), waterFaces_.begin()->first);
    const auto last = waterFaces_.rbegin()->first;
    if (draw == opaqueScene_.end() || *draw > last) return false;

    // Test the central half of each screen axis, within the 65 m ground-detail
    // range. This only selects when to shade terrain, never what to draw.
    auto center = projection;
    center[0][0] *= 2.f;
    center[1][1] *= 2.f;
    OcclusionTiles coverage(center, std::max(width_ / 2, 1), std::max(height_ / 2, 1), 65.f, true);
    for (; draw != opaqueScene_.end() && *draw <= last; ++draw) {
        const auto water = waterFaces_.find(*draw);
        if (water == waterFaces_.end()) continue;
        const auto& face = water->second;
        coverage.add(face.points.data(), 3, face.doubleSided, view);
        if (coverage.fullViewCovered()) return true;
    }
    return false;
}

} // namespace viewer
