#include "renderer.hpp"
#include "crop_renderer.hpp"
#include "scenery_atlas.hpp"
#include "scenery_occlusion.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
void Renderer::setSceneryOcclusion(SceneryOcclusion* occlusion, SceneryStage stage) {
    if (stage == SceneryStage::Off) occlusion = nullptr;
    if (occlusion!=sceneryOcclusion_) {
        if (sparseCapture_ && distantCache_) distantCache_->invalidate();
        sparseCapture_=false;
        sceneryOcclusion_=occlusion;
    }
    sceneryStage_ = occlusion ? stage : SceneryStage::Off;
}

bool Renderer::hiddenScenery(const VisibilityBounds& bounds) const {
    if (!sceneryOcclusion_->hides(bounds)) return false;
    ++sceneryOcclusion_->stats.ranges;
    return true;
}

void Renderer::setAdaptiveScenery(bool enabled) {
    adaptiveScenery_ = enabled;
    if (distantCache_) distantCache_->setAdaptive(enabled);
}

void Renderer::setDistantSceneDistance(float meters) {
    if (meters == 0) return; // Disabled preserves the last useful capture distance.
    if (!std::isfinite(meters) || meters < 0) throw std::invalid_argument("Invalid distant scenery distance");
    if (meters == distantSceneDistance_) return;
    distantSceneDistance_ = meters;
    if (atlas_) atlas_->invalidate();
    if (distantCache_) distantCache_->invalidate();
}
namespace {
VisibilityBounds emptyBounds() {
    return {glm::vec3(std::numeric_limits<float>::max()), glm::vec3(std::numeric_limits<float>::lowest())};
}
void include(VisibilityBounds& target, const VisibilityBounds& bounds) {
    target.minimum = glm::min(target.minimum, bounds.minimum);
    target.maximum = glm::max(target.maximum, bounds.maximum);
}
}

void Renderer::setSceneryAtlas(bool enabled) {
    if (useAtlas_ == enabled) return;
    useAtlas_ = enabled;
    atlas_.reset();
    distantCache_.reset();
    sparseCapture_ = false;
    setDistantSceneCache(distantEnabled_);
}

void Renderer::setDistantSceneCache(bool enabled) {
    // Link on setup even if the spawn has no distant geometry. The first
    // capture still determines the texture dimensions.
    if (enabled && !useAtlas_ && !distantCache_)
        distantCache_ = std::make_unique<DistantSceneCache>(shaderDirectory_);
    if (atlas_) atlas_->invalidate();
    distantEnabled_ = enabled;
    if (distantCache_) distantCache_->invalidate();
}

bool Renderer::largeSceneDraw(const VisibilityBounds& bounds) {
    const auto extent = bounds.maximum - bounds.minimum;
    return std::max(extent.x, extent.z) > 256;
}

void Renderer::prepareDistantScene(const Model& source) {
    fixedExteriorCacheBounds_.assign(fixedExteriorRanges_.size(), emptyBounds());
    wallCacheBounds_.assign(wallRanges_.size(), emptyBounds());
    staticChunks_.resize(source.draws.size());
    staticCacheable_.resize(source.draws.size());
    for (std::size_t i = 0; i < source.draws.size(); ++i) {
        const auto& draw = source.draws[i];
        const auto& bounds = sceneVisibility_.drawBounds(i);
        if (fixedExteriorBatchForDraw_[i] != noBuildingBatch) include(fixedExteriorCacheBounds_[fixedExteriorBatchForDraw_[i]], bounds);
        if (wallBatchForDraw_[i] != noBuildingBatch) include(wallCacheBounds_[wallBatchForDraw_[i]], bounds);
        const auto& mesh = model_.meshes[draw.primitive];
        staticCacheable_[i] = draw.horizontalMotionRadius == 0 && material(model_, mesh.material).alphaMode != "BLEND";
        if (!staticCacheable_[i] || !largeSceneDraw(bounds) ||
            fixedExteriorBatchForDraw_[i] != noBuildingBatch || wallBatchForDraw_[i] != noBuildingBatch) continue;
        prepareStaticChunks(i, source);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::releaseDistantScene() noexcept {
    atlas_.reset();
    distantCache_.reset();
    for (const auto& chunks : staticChunks_)
        if (chunks) glDeleteBuffers(1, &chunks->buffer);
}

bool Renderer::keepStaticBounds(const VisibilityBounds& bounds) const {
    if (staticPass_ == StaticPass::All) return true;
    const bool far = DistantSceneCache::distant(bounds, distantCache_->origin(), distantSceneDistance_);
    return far == (staticPass_ == StaticPass::Far);
}

bool Renderer::hasDistantChunks(StaticChunks& chunks, const glm::mat4& projectionView, glm::vec3 eye) const {
    const auto* range = forestVisibilityRange();
    // A previous hit can prove that a capture is needed only if it still
    // passes the current distance, forest range and camera tests.
    if (chunks.lastDistant) {
        const auto& bounds = chunks.chunks[*chunks.lastDistant].bounds;
        if (DistantSceneCache::distant(bounds, eye, distantSceneDistance_) &&
            (!range || range->intersects(bounds)) && Frustum(projectionView).intersects(bounds.minimum, bounds.maximum))
            return true;
        chunks.lastDistant.reset();
    }
    chunks.visibility.query(projectionView, chunks.visible, range);
    for (const auto id : chunks.visible) {
        if (DistantSceneCache::distant(chunks.chunks[id].bounds, eye, distantSceneDistance_)) {
            chunks.lastDistant = id;
            return true;
        }
    }
    return false;
}

bool Renderer::hasDistantStatic(const Camera& camera, const glm::mat4& projection) {
    const auto eye = camera.position();
    const auto projectionView = projection * camera.view();
    // The ordinary camera list is already prepared. Probe the actual index
    // subsets, not their map-wide parent bounds, without another town query.
    for (const auto index : opaqueScene_) {
        if (!staticCacheable_[index]) continue;
        const auto& chunks = staticChunks_[index];
        if (!chunks) {
            if (DistantSceneCache::distant(cacheBoundsForDraw(index, eye, projection), eye, distantSceneDistance_)) return true;
            continue;
        }
        if (hasDistantChunks(*chunks, projectionView, eye)) return true;
    }
    // Only query foliage if town geometry supplied no cache candidates. Retain
    // spatial acceleration instead of scanning the full tree population.
    if (!forestPatches_.empty()) {
        forestVisibility_.query(projectionView, visibleForests_, forestVisibilityRange());
        for (const auto index : visibleForests_)
            if (!forestDetail_[index] && DistantSceneCache::distant(forestPatches_[index].bounds, eye, distantSceneDistance_)) return true;
    }
    if (!treeInstances_.empty()) {
        const auto& visibility = treeBillboardsForFrame_ ? treeVisibility_ : treeAuthoredVisibility_;
        visibility.query(projectionView, forestDetail_, true, visibleTrees_, forestVisibilityRange());
        for (const auto index : visibleTrees_)
            if (DistantSceneCache::distant(treeCacheBounds_[index], eye, distantSceneDistance_)) return true;
    }
    return false;
}

bool Renderer::keepStaticDraw(std::size_t index) const {
    if (staticPass_ == StaticPass::All || partitionedScenery_) return true;
    if (!staticCacheable_[index]) return staticPass_ == StaticPass::Near;
    const auto& bounds=cacheBoundsForDraw(index, wallBatchEye_, wallBatchProjection_);
    return keepStaticBounds(bounds);
}

// On an occluded refresh both passes have the same camera. Classify each
// opaque source once, before sorting. Map-wide meshes split by chunk at draw.
void Renderer::partitionSceneryDraws(glm::vec3 eye, const glm::mat4& projection) {
    nearOpaqueScene_.clear();
    auto far = opaqueScene_.begin();
    for (const auto index : opaqueScene_) {
        if (staticChunks_[index]) {
            nearOpaqueScene_.push_back(index);
            *far++ = index;
        } else if (!staticCacheable_[index]) {
            nearOpaqueScene_.push_back(index);
        } else {
            const auto& bounds = cacheBoundsForDraw(index, eye, projection);
            if (!DistantSceneCache::distant(bounds, eye, distantSceneDistance_))
                nearOpaqueScene_.push_back(index);
            else if (!hiddenScenery(bounds))
                *far++ = index;
        }
    }
    opaqueScene_.erase(far, opaqueScene_.end());
}

const VisibilityBounds& Renderer::cacheBoundsForDraw(std::size_t index, glm::vec3 eye,
                                                    const glm::mat4& projection) const {
    // Keep complete batches together. Otherwise a cell crossing 1 km could
    // accidentally bake nearby members into the cache or leave seam holes.
    const auto wall = wallBatchForDraw_[index], fixed = fixedExteriorBatchForDraw_[index];
    if (wallBatching_ && wall != noBuildingBatch &&
        !buildingDetailsNear(wallBatchDetails_[wall].bounds, wallBatchDetails_[wall].distance,
                             eye, projection))
        return wallCacheBounds_[wall];
    if (fixedExteriorBatching_ && fixed != noBuildingBatch) return fixedExteriorCacheBounds_[fixed];
    return sceneVisibility_.drawBounds(index);
}

// The town and basic programs get their matrices in each pass. The other
// scenery shaders normally keep their camera uniforms for the whole frame.
void Renderer::setSpecializedSceneryMatrices(const glm::mat4& view, const glm::mat4& gpuProjection) {
    const auto set = [&] {
        glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    };
    if (treeProgram_ || indexedTrees_) {
        selectTreeShader();
        set();
    }
    if (cachedTerrainShader_ && canSpecializeTerrain()) {
        bindBasicProgram(materials_->terrain);
        set();
    }
    if (cropsEnabled_) {
        const auto updateCrop = [&](const auto& program) {
            bindBasicProgram(program.id, program.uniforms);
            set();
        };
        updateCrop(crops_->columns);
        if (daylightTown_) {
            updateCrop(crops_->roofs);
            if (crops_->fastScrub) updateCrop(crops_->daylightScrub);
        }
    }
}

void Renderer::drawStaticScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& gpuProjection,
                               const glm::mat4& liveProjection) {
    forestStats_.volumes = forestStats_.drawCalls = 0;
    const auto projectionView = projection * view;
    selectTownShader();
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(animatedLocation_, GL_FALSE);
    const auto eye = distantCache_->origin();
    // Keep detail and near/far ownership independent of the capture margin.
    beginTownPass(eye, liveProjection, &projection);
    const bool terrain = cachedTerrainShader_ && canSpecializeTerrain();
    if (terrain) {
        bindBasicProgram(materials_->terrain);
        sceneStats_.drawCalls += drawTownSource(opaqueScene_.front(), projectionView, sceneCulling_);
        selectTownShader();
    }
    drawOpaqueTown(terrain ? 1 : 0, projectionView);
    selectBasicShader();
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(gpuProjection));
    if (cropsEnabled_) drawCropColumns(projectionView, nullptr);
    drawTrees(projectionView, TreePass::Camera);
    drawForests(projectionView, false, cameraVisibility_.forests);
}
} // namespace viewer
