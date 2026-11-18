#include "renderer.hpp"
#include "building_batch.hpp"

#include <utility>
#include <algorithm>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

void Renderer::uploadBuildingBatches(const Model& source) {
    auto fixedExteriors = buildFixedExteriorBatches(source);
    auto walls = buildWallBatches(source, sceneVisibility_);
    buildingVisibility_ = BuildingVisibility(source, sceneVisibility_, fixedExteriors, walls);
    uploadMeshes(fixedExteriors.meshes, fixedExteriorModel_);
    fixedExteriorBatchForDraw_ = std::move(fixedExteriors.batchForDraw);
    fixedExteriorBatchDrawn_.assign(fixedExteriors.meshes.size(), false);
    uploadMeshes(walls.meshes, wallModel_);
    wallBatchForDraw_ = std::move(walls.batchForDraw);
    wallBatchDetails_ = std::move(walls.details);
    wallBatchStates_.resize(walls.meshes.size());
}

void Renderer::beginTownPass(glm::vec3 eye, const glm::mat4& projection, bool sunShadow) {
    std::fill(fixedExteriorBatchDrawn_.begin(), fixedExteriorBatchDrawn_.end(), false);
    std::fill(wallBatchStates_.begin(), wallBatchStates_.end(), WallBatchState::Unchecked);
    wallBatchEye_ = eye;
    wallBatchProjection_ = projection;
    wallBatchSunShadow_ = sunShadow;
}

bool Renderer::drawTownSource(std::size_t index, const glm::mat4& projectionView, bool cullGround) {
    const auto& chunks = staticChunks_[index];
    if (chunks && (staticPass_ != StaticPass::All || (cullGround && !chunks->sourceRuns.empty())))
        return drawStaticChunks(index, projectionView);
    if (!keepStaticDraw(index)) return false;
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
        if (state == WallBatchState::Drawn) return false;
        if (state == WallBatchState::Ready) {
            state = WallBatchState::Drawn;
            drawBuildingBatch(wallModel_, wall);
            return true;
        }
    }
    const auto batch = fixedExteriorBatchForDraw_[index];
    if (!fixedExteriorBatching_ || batch == noBuildingBatch) {
        draw(sceneDraws_[index]);
        return true;
    }
    if (fixedExteriorBatchDrawn_[batch]) return false;
    fixedExteriorBatchDrawn_[batch] = true;
    // Camera and light queries select occupied cells independently.
    // The batch contains complete geometry even for members crossing the cell boundary.
    drawBuildingBatch(fixedExteriorModel_, batch);
    return true;
}

void Renderer::drawBuildingBatch(const ModelGPU& model, std::size_t batch) {
    setTerrainGrassDraw(false);
    const auto& mesh = model.meshes[batch];
    applyMaterial(model_, mesh.material, false);
    const glm::mat4 identity(1);
    const glm::mat3 normalIdentity(1);
    glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(identity));
    glUniformMatrix3fv(normalLocation_, 1, GL_FALSE, glm::value_ptr(normalIdentity));
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
}

} // namespace viewer
