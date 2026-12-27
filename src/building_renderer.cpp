#include "renderer.hpp"
#include "building_batch.hpp"
#include "gpu_buildings.hpp"
#include "ground_detail.hpp"
#include "railing_visibility.hpp"

#include <utility>
#include <algorithm>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

void Renderer::uploadBuildingBatches(const Model& source) {
    auto fixedExteriors = buildFixedExteriorBatches(source);
    auto walls = buildWallBatches(source, sceneVisibility_);
    buildingVisibility_ = BuildingVisibility(source, sceneVisibility_, fixedExteriors, walls);
    railingSpans_ = railingMaskSpans(source, fixedExteriors.meshes, model_.textures);
    auto packed = packBuildingDraws(source, std::move(fixedExteriors.meshes), std::move(walls.meshes),
                                    model_.materials, fallback_);
    uploadMeshes(packed.pages, buildingModel_);
    buildingModel_.materials = std::move(packed.materials);
    fixedExteriorRanges_ = std::move(packed.fixedExteriors);
    wallRanges_ = std::move(packed.walls);
    poleRanges_ = std::move(packed.poles);
    for (std::size_t i = 0; i < poleRanges_.size(); ++i)
        sceneDraws_[packed.poleSources[i]].poleCell = &poleRanges_[i];
    fixedExteriorBatchForDraw_ = std::move(fixedExteriors.batchForDraw);
    fixedExteriorBatchDrawn_.assign(fixedExteriorRanges_.size(), false);
    wallBatchForDraw_ = std::move(walls.batchForDraw);
    wallBatchDetails_ = std::move(walls.details);
    wallBatchStates_.resize(wallRanges_.size());
}

void Renderer::drawNearWallDepth(std::size_t first) {
    // A few close facades can cover several layers of expensive wall shading.
    // Use only individual opaque meshes from the live building prefix. A
    // batch representative can stand for a different, closed shell.
    constexpr float reach = 20.f; // Metres to the closest point of the facade bounds.
    bool started = false;
    for (; first < opaqueScene_.size(); ++first) {
        const auto index = opaqueScene_[first];
        const auto& source = sceneDraws_[index];
        if (source.surface != GroundSurface::None) break;
        if (wallBatchForDraw_[index] != noBuildingBatch || fixedExteriorBatchForDraw_[index] != noBuildingBatch ||
            staticChunks_[index] || source.poleCell) continue;
        const auto& surface = material(model_, model_.meshes[source.primitive].material);
        if (surface.wallFinish == WallFinish::None || surface.alphaMode != "OPAQUE") continue;
        const auto& bounds = sceneVisibility_.drawBounds(index);
        const auto delta = wallBatchEye_ - glm::clamp(wallBatchEye_, bounds.minimum, bounds.maximum);
        if (glm::dot(delta, delta) > reach * reach || !keepStaticDraw(index)) continue;

        if (!started) {
            // Bias away from the eye. The regular pass still owns the final
            // depth and resolves coplanar ties in the original source order.
            glUniform1i(shadowPassLocation_, GL_TRUE);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0, sceneReversedDepth ? -8.f : 8.f);
            started = true;
        }
        draw(source);
        ++sceneStats_.drawCalls;
    }
    if (!started) return;
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUniform1i(shadowPassLocation_, GL_FALSE);
}

std::size_t Renderer::drawBuildingPrefix(std::size_t first, const glm::mat4& query, const OcclusionView* occlusion) {
    // Let an initial portion of the source-ordered scene populate depth
    // before testing later walls and roofs. Never move a draw across a tie.
    const auto start = first + (opaqueScene_.size() - first) / 8;
    // Generated maps group buildings before roads. Stop at the first ground
    // or water draw even on interleaved maps, preserving every depth tie.
    while (first < opaqueScene_.size() && sceneDraws_[opaqueScene_[first]].surface == GroundSurface::None) {
        if (gpuBuildings_ && first == start) {
            sceneStats_.drawCalls += flushBuildingDraws();
            gpuBuildings_->collecting_ = true;
        }
        sceneStats_.drawCalls += drawTownSource(opaqueScene_[first], query, sceneCulling_, occlusion);
        ++first;
    }
    sceneStats_.drawCalls += flushBuildingDraws();
    if (gpuBuildings_ && gpuBuildings_->collecting_) sceneStats_.drawCalls += gpuBuildings_->finish();
    return first;
}

void Renderer::drawOpaqueTown(std::size_t first, const glm::mat4& query, const OcclusionView* occlusion) {
    auto next = opaqueScene_.begin() + first;
    const auto drawThrough = [&](const auto end) {
        for (; next != end; ++next)
            sceneStats_.drawCalls += drawTownSource(*next, query, sceneCulling_, occlusion);
        sceneStats_.drawCalls += flushBuildingDraws();
    };
    // Opaque draws are sorted by source ID. Split at the few asphalt meshes
    // only while wet, keeping source order and the dry shaders unchanged.
    if (wetAsphalt_ && weather_.roadWetness > 0) {
        for (const auto index : asphaltSources_) {
            const auto road = std::lower_bound(next, opaqueScene_.end(), index);
            if (road == opaqueScene_.end()) break;
            if (*road != index) continue;
            drawThrough(road);
            selectWetAsphaltShader();
            sceneStats_.drawCalls += drawTownSource(*next++, query, sceneCulling_, occlusion);
            selectTownShader();
        }
    }
    drawThrough(opaqueScene_.end());
}

void Renderer::beginTownPass(glm::vec3 eye, const glm::mat4& projection,
                             const glm::mat4* cameraLens, bool sunShadow) {
    buildingCounts_.clear();
    buildingOffsets_.clear();
    std::fill(fixedExteriorBatchDrawn_.begin(), fixedExteriorBatchDrawn_.end(), false);
    std::fill(wallBatchStates_.begin(), wallBatchStates_.end(), WallBatchState::Unchecked);
    wallBatchEye_ = eye;
    wallBatchProjection_ = projection;
    wallBatchSunShadow_ = sunShadow;
    railingScale_ = cameraLens ? railingProjectionScale(width_, height_, projection, *cameraLens) : 0;
}

std::size_t Renderer::drawTownSource(std::size_t index, const glm::mat4& projectionView, bool cullChunks,
                                     const OcclusionView* cachedVisibility) {
    const auto& chunks = staticChunks_[index];
    if (chunks && (atlasActive_ || staticPass_ != StaticPass::All || (cullChunks && !chunks->sourceRuns.empty()))) {
        if (gpuBuildings_ && gpuBuildings_->collecting_)
            throw std::logic_error("GPU building trial requires a contiguous static building prefix");
        const auto pending = flushBuildingDraws();
        selectStaticChunks(index, projectionView, cullChunks);
        return pending + drawSelectedChunks(index);
    }
    if (!keepStaticDraw(index)) return 0;
    if (cachedVisibility) {
        const auto& submitted=cacheBoundsForDraw(index,wallBatchEye_,wallBatchProjection_);
        // A representative can submit an entire batch. A source-only proof
        // applies only when this draw actually submits that individual source.
        if (cachedVisibility->hiddenSources && (*cachedVisibility->hiddenSources)[index] &&
            &submitted==&sceneVisibility_.drawBounds(index)) return 0;
        if (cachedVisibility->coneCount && cachedVisibility->hides(submitted)) return 0;
    }
    const auto wall = wallBatchForDraw_[index];
    if (wallBatching_ && wall != noBuildingBatch) {
        auto& state = wallBatchStates_[wall];
        if (state == WallBatchState::Unchecked) {
            const auto& detail = wallBatchDetails_[wall];
            // Sun always casts the simple shell. Camera and flashlight cells
            // must be wholly far, including offscreen members, to batch safely.
            state = wallBatchSunShadow_ || !buildingDetailsNear(detail.bounds, detail.distance,
                                                               wallBatchEye_, wallBatchProjection_)
                ? WallBatchState::Ready : WallBatchState::Individual;
        }
        if (state == WallBatchState::Drawn) return 0;
        if (state == WallBatchState::Ready) {
            state = WallBatchState::Drawn;
            if (gpuBuildings_ && gpuBuildings_->collecting_) {
                gpuBuildings_->queue(wallRanges_[wall], gpuBuildings_->walls_[wall]);
                return 0;
            }
            return queueBuildingDraw(wallRanges_[wall]);
        }
    }
    const auto batch = fixedExteriorBatchForDraw_[index];
    if (!fixedExteriorBatching_ || batch == noBuildingBatch) {
        if (gpuBuildings_ && gpuBuildings_->collecting_) {
            gpuBuildings_->items_.push_back({nullptr, index});
            return 0;
        }
        const auto& source = sceneDraws_[index];
        if (source.poleCell) return queueBuildingDraw(*source.poleCell);
        const auto pending = flushBuildingDraws();
        draw(source);
        return pending + 1;
    }
    if (fixedExteriorBatchDrawn_[batch]) return 0;
    fixedExteriorBatchDrawn_[batch] = true;
    if (railingSpans_[batch] > 0 && railingScale_ > 0) {
        // Test the whole cell, including members beyond the representative.
        // A discarded mask must not interrupt the surrounding solid ranges.
        const auto& bounds = fixedExteriorCacheBounds_[batch];
        const auto offset = wallBatchEye_ - glm::clamp(wallBatchEye_, bounds.minimum, bounds.maximum);
        const float limit = railingSpans_[batch] * railingScale_ + 1.f;
        if (glm::dot(offset, offset) > limit * limit) return 0;
    }
    if (gpuBuildings_ && gpuBuildings_->collecting_) {
        gpuBuildings_->queue(fixedExteriorRanges_[batch], gpuBuildings_->fixed_[batch]);
        return 0;
    }
    // Camera and light queries select occupied cells independently.
    // The batch contains complete geometry even for members crossing the cell boundary.
    return queueBuildingDraw(fixedExteriorRanges_[batch]);
}

std::size_t Renderer::queueBuildingDraw(const BuildingDrawRange& range) {
    // Ordinary draws flush the queue before changing GL state. Consecutive
    // building ranges can therefore keep the same world transform and VAO.
    const bool first = buildingCounts_.empty();
    const bool changePage = first || pendingBuildingPage_ != range.page;
    const bool changeMaterial = first || pendingBuildingMaterial_ != range.material;
    std::size_t calls = 0;
    if (changePage || changeMaterial) {
        calls = flushBuildingDraws();
        if (first) {
            setGroundSurface(GroundSurface::None);
            const glm::mat4 identity(1);
            const glm::mat3 normalIdentity(1);
            glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(identity));
            glUniformMatrix3fv(normalLocation_, 1, GL_FALSE, glm::value_ptr(normalIdentity));
        }
        if (changePage) {
            glBindVertexArray(buildingModel_.meshes[range.page].vao);
            pendingBuildingPage_ = range.page;
        }
        if (changeMaterial) {
            applyMaterial(model_, buildingModel_.materials[range.material], false, range.packedSolid);
            pendingBuildingMaterial_ = range.material;
        }
    }
    buildingCounts_.push_back(range.count);
    buildingOffsets_.push_back(reinterpret_cast<const void*>(range.firstIndex * sizeof(std::uint32_t)));
    return calls;
}

std::size_t Renderer::flushBuildingDraws() {
    if (buildingCounts_.empty()) return 0;
    if (buildingCounts_.size() == 1)
        glDrawElements(GL_TRIANGLES, buildingCounts_.front(), GL_UNSIGNED_INT, buildingOffsets_.front());
    else
        glMultiDrawElements(GL_TRIANGLES, buildingCounts_.data(), GL_UNSIGNED_INT, buildingOffsets_.data(),
                            static_cast<GLsizei>(buildingCounts_.size()));
    buildingCounts_.clear();
    buildingOffsets_.clear();
    return 1;
}

} // namespace viewer
