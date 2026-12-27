#include "renderer.hpp"
#include "shader_program.hpp"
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

std::optional<glm::vec3> Renderer::updateWaterImmersion(glm::vec3 eye, const glm::mat4& view,
                                                          const glm::mat4& projection) {
    if (waterTriangles_.empty()) return {};
    // The part of the lake between the eye and the near plane gets clipped.
    // Test the plane against the local surface, including its creek gradient.
    const float near = projection[3][2] / (projection[2][2]-1.f);
    const float reach = near * glm::length(glm::vec3(1.f/projection[0][0],1.f/projection[1][1],1));
    float depth = -std::numeric_limits<float>::infinity();
    glm::vec3 normal(0,1,0);
    if (cabinWaterDepth_) {
        // Zero is also the dry cabin sentinel, even below an exterior lake.
        if (*cabinWaterDepth_ > 0) depth = *cabinWaterDepth_;
    } else {
        waterIndex_.query({{eye.x,eye.y-reach,eye.z},{eye.x,std::numeric_limits<float>::max(),eye.z}}, waterCandidates_);
        for (const auto i : waterCandidates_) {
            const auto& t = waterTriangles_[i];
            float height;
            if (triangleHeightAtXZ(t[0],t[1],t[2],eye.x,eye.z,height) && height-eye.y > depth) {
                depth = height-eye.y;
                normal = glm::cross(t[1]-t[0],t[2]-t[0]);
                normal /= normal.y;
            }
        }
    }
    const auto n = glm::mat3(view)*normal;
    // Signed water depth at any point (x,y) in normalized screen coordinates.
    const glm::vec3 plane(-near*n.x/projection[0][0],-near*n.y/projection[1][1],depth+near*n.z);
    const float span = std::abs(plane.x)+std::abs(plane.y);
    const bool split = plane.z > -span && plane.z < span;
    const float immersion = !split && (depth > 0 || plane.z > 0) ? 1.f : 0.f;
    if (distantCache_ && immersion != waterImmersion_) distantCache_->invalidate();
    waterImmersion_ = immersion;
    if (split) return plane;
    return {};
}

void Renderer::drawWaterline(glm::vec3 plane, const glm::mat4& projection) {
    if (!waterlineProgram_) {
        waterlineProgram_ = createShaderProgram(shaderDirectory_/"ambient_occlusion.vert",shaderDirectory_/"waterline.frag");
        glGenVertexArrays(1,&waterlineVao_);
    }
    // Copy depth only on split frames. This works for both renderbuffer
    // and texture attachments without sampling the active draw target.
    glActiveTexture(GL_TEXTURE0);
    if (!waterlineDepth_) {
        glGenTextures(1,&waterlineDepth_);
        glBindTexture(GL_TEXTURE_2D,waterlineDepth_);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT32F,width_,height_,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER,framebuffer_);
    glBindTexture(GL_TEXTURE_2D,waterlineDepth_);
    glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,width_,height_);
    const auto water = waterAtmosphere();
    const auto tint = water.backgroundSrgb();
    const float offset = sceneReversedDepth ? projection[2][2] : (projection[2][2]-1.f)*.5f;
    const float scale = sceneReversedDepth ? projection[3][2] : projection[3][2]*.5f;
    glUseProgram(waterlineProgram_);
    glUniform3fv(glGetUniformLocation(waterlineProgram_,"plane"),1,&plane.x);
    glUniform4f(glGetUniformLocation(waterlineProgram_,"silt"),tint.x,tint.y,tint.z,water.density);
    glUniform4f(glGetUniformLocation(waterlineProgram_,"projection"),1/projection[0][0],1/projection[1][1],offset,scale);
    glFrontFace(GL_CCW);
    glBindVertexArray(waterlineVao_);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindTexture(GL_TEXTURE_2D,0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

Renderer::TerrainPass Renderer::terrainPass(const glm::mat4& view, const glm::mat4& projection,
                                             const OcclusionView* occlusion, bool cacheRequested) const {
    if (deferredTerrainOverride_) return *deferredTerrainOverride_ ? TerrainPass::Deferred : TerrainPass::Direct;
    if (occlusion || !groundTexturesEnabled()) return TerrainPass::Direct;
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
