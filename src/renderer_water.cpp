#include "renderer.hpp"
#include "occlusion_tiles.hpp"
#include "triangle_height.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {

void Renderer::recordWaterFaces(std::size_t source, const Primitive& mesh, const DrawGPU& draw,
                                std::vector<VisibilityBounds>& bounds) {
    const auto& surface = material(model_, mesh.material);
    float largest = 0.f;
    std::size_t representative = 0;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        std::array<glm::vec3, 3> points;
        for (std::size_t j = 0; j < points.size(); ++j)
            points[j] = draw.transform * glm::vec4(mesh.vertices[mesh.indices[i + j]].position, 1.f);
        const float area = std::abs(glm::cross(points[1] - points[0], points[2] - points[0]).y);
        if (area == 0.f) continue;
        if (area > largest) {
            largest = area;
            representative = waterTriangles_.size();
        }
        if (draw.mirrored) std::swap(points[1], points[2]);
        waterTriangles_.push_back(points);
        bounds.push_back({glm::min(points[0], glm::min(points[1], points[2])),
                          glm::max(points[0], glm::max(points[1], points[2]))});
    }
    // Late terrain shading needs just one representative opaque face per batch.
    if (largest > 0.f && surface.alphaMode == "OPAQUE")
        waterFaces_.emplace(source, WaterFace{representative, surface.doubleSided});
}

void Renderer::updateWaterImmersion(glm::vec3 eye) {
    if (waterTriangles_.empty()) return;
    // Query upward from the actual eye, even when the surface is behind the camera.
    waterIndex_.query({eye, {eye.x, std::numeric_limits<float>::max(), eye.z}}, waterCandidates_);
    float depth = 0.f;
    for (const auto i : waterCandidates_) {
        const auto& t = waterTriangles_[i];
        float height;
        if (triangleHeightAtXZ(t[0], t[1], t[2], eye.x, eye.z, height))
            depth = std::max(depth, height - eye.y);
    }
    const float immersion = glm::smoothstep(0.f, .15f, cabinWaterDepth_.value_or(depth));
    if (distantCache_ && immersion != waterImmersion_) distantCache_->invalidate();
    waterImmersion_ = immersion;
}

Renderer::TerrainPass Renderer::terrainPass(const glm::mat4& view, const glm::mat4& projection,
                                             const OcclusionView* occlusion, bool cacheRequested) const {
    if (deferredTerrainOverride_) return *deferredTerrainOverride_ ? TerrainPass::Deferred : TerrainPass::Direct;
    if (occlusion || !groundDetailEnabled_) return TerrainPass::Direct;
    // With a single-image cache the live draw is bounded even when looking
    // down a road and no chunk is far enough to require a capture. Let walls
    // and pavement reject the ground they cover before shading it.
    if (cacheRequested) {
        if (!sceneCulling_ || opaqueScene_.size() < 2) return TerrainPass::Direct;
        if (!hasEarlyCrowd_) return TerrainPass::Deferred;
        // Keep the original depth test against actors, including ties. A few
        // distant bodies still leave enough ground to justify sampling it.
        return earlyCrowdCoverage_ < .10f ? TerrainPass::AdaptiveDirect : TerrainPass::Direct;
    }
    if (waterFaces_.empty()) return TerrainPass::Direct;
    auto draw = std::lower_bound(opaqueScene_.begin(), opaqueScene_.end(), waterFaces_.begin()->first);
    const auto last = waterFaces_.rbegin()->first;
    if (draw == opaqueScene_.end() || *draw > last) return TerrainPass::Direct;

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
        coverage.add(waterTriangles_[face.triangle].data(), 3, face.doubleSided, view);
        if (coverage.fullViewCovered()) return TerrainPass::Deferred;
    }
    return TerrainPass::Direct;
}

} // namespace viewer
