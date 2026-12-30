#include "renderer.hpp"
#include "crop_renderer.hpp"
#include "gpu_trees.hpp"
#include "scenery_atlas.hpp"
#include "tree_color.hpp"
#include "prepared_vegetation.hpp"
#include "shader_program.hpp"
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace viewer {
void Renderer::setTreeCanopyShading(bool enabled) {
    if (treeCanopyShading_ == enabled) return;
    treeCanopyShading_ = enabled;
    invalidateVegetationCache();
    if (distantCache_) distantCache_->invalidate();
    if (atlas_) atlas_->invalidate();
}

std::vector<VisibilityBounds> Renderer::uploadTrees(const TreeLayer& trees, const ForestLayer* forests) {
    vegetationBlastMotion_ = VegetationBlastMotion(trees.instances);
    std::optional<glm::vec3> canopyColor;
    if (forests && forests->volumes.materials.size() > ForestLayer::canopyMaterialIndex)
        canopyColor = forests->prepared ? forests->prepared->means.at(ForestLayer::canopyMaterialIndex) :
            visibleTextureColor(forests->volumes,
            forests->volumes.materials[ForestLayer::canopyMaterialIndex]);
    if (!trees.instances.empty() && instancedLocation_ < 0)
        throw std::runtime_error("Tree rendering requires basic.vert with uInstanced and matrix attributes 4-7");
    if (trees.instances.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
        throw std::runtime_error("Too many tree instances for an OpenGL instanced draw");
    treeInstances_.reserve(trees.instances.size());
    treeRecords_.reserve(trees.instances.size());
    treeAuthoredBounds_.reserve(trees.instances.size());
    visibleTrees_.reserve(trees.instances.size());
    shadowTrees_.reserve(trees.instances.size());
    std::vector<std::size_t> counts(trees.assets.size(), 0);
    const auto canopy = estimateTreeCanopyShade(trees.instances);
    for (std::size_t i = 0; i < trees.instances.size(); ++i) {
        const auto& instance = trees.instances[i];
        if (instance.asset >= trees.assets.size()) throw std::runtime_error("Tree instance references an unknown asset");
        const float soilRadius = instance.collidable ? glm::clamp(instance.dimensions.y * .105f, .55f, 1.65f) : 0.f;
        treeInstances_.push_back({instance.asset, glm::vec3(instance.transform[3]), soilRadius});
        treeRecords_.push_back({instance.transform, canopy[i]});
        treeAuthoredBounds_.push_back(vegetationBlastBounds(instance));
        ++counts[instance.asset];
    }
    GLint maxSide;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSide);
    const auto map = buildCanopyMap(trees.instances, maxSide);
    if (!map.texels.empty()) {
        canopyUV_ = glm::vec4(map.origin, map.scale);
        canopyHeight_ = map.height;
        glGenTextures(1, &canopyMap_);
        glBindTexture(GL_TEXTURE_2D, canopyMap_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, map.size.x, map.size.y, 0, GL_RG,
                     GL_UNSIGNED_BYTE, map.texels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    // Allocate ownership slots before making any per-asset GL objects, so constructor
    // cleanup covers partially uploaded models and instance buffers on failure.
    treeBatches_.resize(trees.assets.size());
    for (std::size_t index = 0; index < trees.assets.size(); ++index) {
        const auto& source = trees.assets[index].model;
        auto& batch = treeBatches_[index];
        if (treeBillboardModeLocation_ >= 0 && treeBillboardPivotLocation_ >= 0)
            batch.billboard = treeBillboardLayout(source);
        batch.shrub = source.draws.size()==1 && source.draws.front().name=="forest_shrub";
        const auto& prepared=trees.assets[index].prepared;
        PreparedVegetation fallback;
        if (!prepared) prepareVegetationGeometry(trees.assets[index],fallback);
        const auto& data = prepared ? *prepared : fallback;
        batch.cards = data.cards;
        uploadModel(source, batch.model, &data.geometry, nullptr, prepared.get(), vegetationPaint(trees.assets[index]));
        for (const auto& texture : source.textures)
            batch.textureFilters.push_back({texture.minFilter, texture.magFilter});
        if (canopyColor && trees.assets[index].matchCanopyColor) {
            batch.model.materials = matchTreeTextureColors(source, *canopyColor, prepared.get());
            // Shrubs sit below the crown. Compensate for the combined
            // canopy and forest tint without changing their coverage.
            if (batch.shrub)
                for (auto& m : batch.model.materials) m.baseColor *= glm::vec4(1.84f,1.9f,2.1f,1.f);
        }
        batch.visibleInstances[0].reserve(counts[index]);
        glGenBuffers(1, &batch.instanceBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, batch.instanceBuffer);
        for (const auto& mesh : batch.model.meshes) {
            const auto& mat = material(batch.model, mesh.material);
            if (!mat.doubleSided || !mat.unlit || mat.alphaMode != "MASK")
                throw std::runtime_error("Instanced tree materials must be double-sided, unlit alpha masks");
            glBindVertexArray(mesh.vao);
            for (GLuint column = 0; column < 4; ++column) {
                const GLuint location = 4 + column;
                glEnableVertexAttribArray(location);
                glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, sizeof(TreeGPUInstance),
                                      reinterpret_cast<const void*>(offsetof(TreeGPUInstance, transform) + column * sizeof(glm::vec4)));
                glVertexAttribDivisor(location, 1);
            }
            // Attribute 8 is animation info on zombie VAOs, canopy data on tree
            // VAOs. The uniform selects its meaning; both retain matrix slots 4-7.
            glEnableVertexAttribArray(8);
            glVertexAttribPointer(8, 4, GL_FLOAT, GL_FALSE, sizeof(TreeGPUInstance),
                                  reinterpret_cast<const void*>(offsetof(TreeGPUInstance, canopy)));
            glVertexAttribDivisor(8, 1);
        }
        for (const auto& draw : source.draws) {
            const auto& mesh = batch.model.meshes.at(draw.primitive);
            batch.draws.push_back({draw.primitive, draw.transform, glm::inverseTranspose(glm::mat3(draw.transform)),
                                   glm::vec3(draw.transform * glm::vec4(mesh.center, 1)),
                                   glm::determinant(glm::mat3(draw.transform)) < 0});
        }
    }
    setTreeNearestFiltering(true);
    treeStats_.total = treeInstances_.size();
    std::vector<VisibilityBounds> bounds;
    bounds.reserve(trees.instances.size());
    for (const auto& instance : trees.instances) {
        const auto& layout = treeBatches_[instance.asset].billboard;
        bounds.push_back(layout ? treeBillboardBounds(instance, trees.assets[instance.asset].model, *layout)
                                : vegetationBlastBounds(instance));
    }
    return bounds;
}

void Renderer::uploadTreeRecords(const std::string& treeDefines) {
    // Five RGBA32F texels per tree, in the same source order as the BVH IDs.
    // Small texture-buffer limits are legal in GL 3.3. Keep the streamed
    // path for those devices and for moving vegetation and shadow passes.
    static_assert(sizeof(TreeGPUInstance) == 5 * sizeof(glm::vec4));
    GLint limit = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &limit);
    if (treeInstances_.size() > static_cast<std::size_t>(limit / 5)) return;
    const auto defines = treeDefines + "\n#define INDEXED_TREES 1\n#define TOWN_DAYLIGHT 1";
    const auto compile = [&](IndexedTreeShader& shader, const std::string& flags) {
        shader.program = createShaderProgram(shaderDirectory_ / "basic.vert", shaderDirectory_ / "basic.frag", flags);
        shader.uniforms = BasicShaderUniforms(shader.program);
        shader.records = glGetUniformLocation(shader.program, "uTreeRecords");
        shader.wind = glGetUniformLocation(shader.program, "uTreeWind");
    };
    compile(indexedTreeColor_, defines);
    // One colour program covers every asset, including distant captures.
    // Check the actual uploaded textures once, before specializing the mask.
    const auto fixedMasks = [this](const TreeBatch& batch) {
        return std::all_of(batch.model.meshes.begin(), batch.model.meshes.end(), [&](const MeshGPU& mesh) {
            const auto& mat = material(batch.model, mesh.material);
            return batch.model.baseTexture(mat) && mat.minifiedAlphaCutoff == 0.f;
        });
    };
    if (std::all_of(treeBatches_.begin(), treeBatches_.end(), fixedMasks)) {
        // Share one program across all detail levels for weather and extra
        // lights. In clear daylight, also specialize the crown calculation.
        const auto daylight = defines + "\n#define DAYLIGHT_TREES";
        compile(daylightTreeColor_, daylight);
        for (std::size_t i = 0; i < clearDayTreeColors_.size(); ++i)
            compile(clearDayTreeColors_[i], daylight + "\n#define CLEAR_DAY_TREE_DETAIL " + std::to_string(i));
    }
    // Only unrestricted camera views can omit the per-fragment forest cutoff.
    compile(indexedTreeDepth_, defines + "\n#define TREE_DEPTH 1\n#define TREE_CAMERA_DEPTH 1");
    compile(indexedTreeClippedDepth_, defines + "\n#define TREE_DEPTH 1");
    glGenBuffers(1, &treeRecordBuffer_);
    glBindBuffer(GL_TEXTURE_BUFFER, treeRecordBuffer_);
    glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(treeRecords_.size() * sizeof(TreeGPUInstance)),
                 treeRecords_.data(), GL_STATIC_DRAW);
    glGenTextures(1, &treeRecordTexture_);
    glBindTexture(GL_TEXTURE_BUFFER, treeRecordTexture_);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, treeRecordBuffer_);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    for (auto& batch : treeBatches_) {
        batch.indexedVaos.resize(batch.model.meshes.size());
        for (std::size_t i = 0; i < batch.indexedVaos.size(); ++i) {
            const auto& mesh = batch.model.meshes[i];
            glGenVertexArrays(1, &batch.indexedVaos[i]);
            glBindVertexArray(batch.indexedVaos[i]);
            glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
            bindMeshAttributes(false);
            glBindBuffer(GL_ARRAY_BUFFER, batch.instanceBuffer);
            glEnableVertexAttribArray(4);
            glVertexAttribIPointer(4, 1, GL_UNSIGNED_INT, sizeof(GLuint), nullptr);
            glVertexAttribDivisor(4, 1);
        }
    }
}

void Renderer::chooseDaylightTreeColor(const DayNightLighting& lighting, const Atmosphere& atmosphere,
                                       const SceneBeams& beams) {
    // Indexed trees already require full daylight and no explosion lights.
    // A missing program means at least one asset needs general mask handling.
    const auto& fog = atmosphere.groundFog;
    sceneStats_.daylightTrees = daylightTreeColor_.program && dayNight_ && sky_ && waterImmersion_ == 0.f &&
                                fog.startDistance == 0.f && fog.density > 0.f;
    // Keep the cheaper program for a player on foot near one parked car.
    sceneStats_.clearDayTrees = sceneStats_.daylightTrees && weather_.rain == 0.f &&
        lighting.clearSkyWeight(weather_.overcast, weather_.mist) == 1.f && remoteFlashlightCount_ == 0 &&
        beams.headlightCount <= 1 && beams.rearLampGroupCount == 0 && beams.muzzleFlashFar == 0.f;
}

void Renderer::selectTreeShader() {
    if (indexedTrees_) {
        const auto& shader = cameraTreeColorShader();
        bindBasicProgram(shader.program, shader.uniforms);
    } else bindBasicProgram(treeProgram_, treeUniforms_);
}

void Renderer::setTreeBillboardDistance(float meters) {
    if (!std::isfinite(meters) || meters < 0) throw std::invalid_argument("Tree billboard distance must be finite and nonnegative");
    if (meters != treeBillboardDistance_) {
        atlas_.reset();
        invalidateVegetationCache();
    }
    treeBillboardDistance_ = meters;
}

void Renderer::setTreeCardShape(TreeCardShape shape, bool shrubOutlines) {
    if (treeCardShape_ == shape && shrubOutlines_ == shrubOutlines) return;
    treeCardShape_ = shape;
    shrubOutlines_ = shrubOutlines;
    invalidateVegetationCache();
    setDistantSceneCache(distantEnabled_);
    if (gpuTrees_) gpuTrees_->uploadCommands();
}

void Renderer::setTreeNearestFiltering(bool enabled) {
    invalidateVegetationCache();
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    for (const auto& batch : treeBatches_)
        for (std::size_t i = 0; i < batch.model.textures.size(); ++i) {
            const auto texture = batch.model.textures[i];
            if (!texture) continue;
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                            enabled ? GL_NEAREST_MIPMAP_NEAREST : batch.textureFilters[i][0]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                            enabled ? GL_NEAREST : batch.textureFilters[i][1]);
        }
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
}

void Renderer::updateVegetationBlasts(const std::vector<GrenadeExplosion>& explosions) {
    if (crops_) crops_->updateBlasts(explosions);
    for (const auto& bend : vegetationBends_)
        treeRecords_[bend.instance].transform = bend.rest;
    vegetationBends_ = vegetationBlastMotion_.sample(explosions);
    for (const auto& bend : vegetationBends_)
        treeRecords_[bend.instance].transform = bend.transform;
}

void Renderer::drawTrees(const glm::mat4& projectionView, TreePass pass,
                         const OcclusionView* occlusion, bool reuseCaptureSelection) {
    const auto depth = prepareTreeBatches(projectionView, pass, occlusion, reuseCaptureSelection);
    drawPreparedTrees(pass, depth);
}

Renderer::TreeDepth Renderer::treeDepthMode(TreePass pass, const OcclusionView* occlusion) const {
    if (pass != TreePass::Camera || staticPass_ == StaticPass::Far || useAtlas_ ||
        vegetationStats_.active || occlusion) return TreeDepth::None;
    if (!gpuTreesActive_ && treeDepthOrdering_ && treeBillboardsForFrame_ && (indexedTrees_ || !daylightTown_))
        return TreeDepth::Grouped;
    // Indirect draws, scopes and unordered indexed lists retain the original full pass.
    return (gpuTreesActive_ || indexedTrees_) && !forestViewRange_ ? TreeDepth::Full : TreeDepth::None;
}

Renderer::TreeDepth Renderer::prepareTreeBatches(const glm::mat4& projectionView, TreePass pass,
                                                const OcclusionView* occlusion, bool reuseCaptureSelection) {
    const bool shadowPass = pass != TreePass::Camera;
    if (!shadowPass) {
        treeStats_.visible = 0;
        treeStats_.drawCalls = 0;
        treeStats_.depthTriangles = 0;
        if (!reuseCaptureSelection) treeStats_.queriedForestPatches = 0;
        treeStats_.fullDetail = treeStats_.sideBillboards = treeStats_.topBillboards = treeStats_.triangles = 0;
    }
    if (treeInstances_.empty()) return TreeDepth::None;
    auto& selected = shadowPass ? shadowTrees_ : visibleTrees_;
    // Casters use the light volume independently of color visibility and the
    // --no-tree-culling flag. Always keep caster selection spatially bounded.
    const bool billboards = !shadowPass && treeBillboardsForFrame_;
    const auto* range = forestVisibilityRange();
    if (gpuTreesActive_) {
        if (occlusion || !indexedTrees_ || vegetationStats_.active || atlasActive_ ||
            !treeCulling_ || !treeDepthOrdering_ || !treeBillboardsForFrame_)
            throw std::logic_error("GPU tree comparison needs indexed daylight trees and standard visibility");
        selected.clear();
        gpuTrees_->prepare(projectionView, pass);
    } else if (!reuseCaptureSelection) {
        const auto& visibilityIndex = billboards ? treeVisibility_ : treeAuthoredVisibility_;
        auto& temporal = pass == TreePass::Camera ? cameraVisibility_ :
                         pass == TreePass::SunShadow ? sunShadowVisibility_ : flashlightVisibility_;
        auto& treeTemporal = billboards ? temporal.billboardTrees : temporal.authoredTrees;
        // Between refreshes the foreground only needs trees intersecting the
        // capture radius. The billboard BVH uses the same conservative bounds
        // as the exact 3D split below. Authored bounds can be smaller.
        HorizontalVisibilityRange foreground;
        const auto* queryRange = range;
        if (!shadowPass && liveVegetation_ && billboards && !range) {
            queryRange = &*liveVegetation_;
        } else if (staticPass_ == StaticPass::Near && billboards && !range) {
            const auto origin = distantCache_->origin();
            foreground = {{origin.x, origin.z}, distantSceneDistance_};
            queryRange = &foreground;
        }
        // A predicted refresh must not displace the live camera's continuous
        // frustum history or feed a wider selection to the foreground.
        auto& history = !shadowPass && staticPass_ == StaticPass::Far && distantCache_->stats.expanded
            ? captureFrustum_ : treeFrustum_;
        const auto visibility = billboards && treeCulling_ && !atlasActive_ && !liveVegetation_ && !range
            ? history.query(projectionView, treeViewEye_, forestDetail_, selected, queryRange)
            : visibilityIndex.query(projectionView, forestDetail_, shadowPass || treeCulling_,
                  selected, queryRange, &treeTemporal, !shadowPass && atlasActive_ ? atlas_->trees() : nullptr);
        // When the views match, both passes filter the same sorted list.
        if (!shadowPass && treeDepthOrdering_)
            treeDepthOrder_.sort(selected, treeViewEye_, treeViewForward_);
        if (!shadowPass) treeStats_.queriedForestPatches = visibility.queriedPatches;
    }
    const bool indexed = gpuTreesActive_ || (!shadowPass && indexedTrees_);
    const auto depth = treeDepthMode(pass, occlusion);
    const bool groupedDepth = depth == TreeDepth::Grouped;
    for (auto& batch : treeBatches_) {
        if (groupedDepth) batch.depthEnds = {};
        if (indexed) for (auto& ids : batch.visibleIds) ids.clear();
        else for (auto& instances : batch.visibleInstances) instances.clear();
    }
    const Frustum frustum(projectionView);
    std::size_t drawn = 0, nearby = 0;
    for (const auto index : selected) {
        if (!shadowPass && !keepVegetationBounds(treeCacheBounds_[index])) continue;
        if (occlusion && occlusion->hides(treeCacheBounds_[index])) continue;
        const auto& instance = treeInstances_[index];
        auto& batch = treeBatches_[instance.asset];
        const auto mode = billboards && batch.billboard
            ? treeBillboardMode(instance.root, treeViewEye_, treeBillboardDistance_)
            : TreeBillboardMode::Full;
        // The broad query covers every rotated pose. A nearby tree still uses
        // its authored bounds, avoiding extra full-card draws at the view edge.
        if (billboards && batch.billboard && mode == TreeBillboardMode::Full) {
            const auto& bounds = treeAuthoredBounds_[index];
            if ((treeCulling_ && !frustum.intersects(bounds.minimum, bounds.maximum)) ||
                (range && !range->intersects(bounds))) continue;
        }
        ++drawn;
        const auto level = static_cast<std::size_t>(mode);
        if (indexed) batch.visibleIds[level].push_back(static_cast<GLuint>(index));
        else batch.visibleInstances[level].push_back(treeRecords_[index]);
        if (mode == TreeBillboardMode::Side) ++treeStats_.sideBillboards;
        else if (mode == TreeBillboardMode::Top) ++treeStats_.topBillboards;
        else if (!shadowPass) {
            ++treeStats_.fullDetail;
            // Shrubs without a billboard also use full detail from high above.
            const auto offset = instance.root - treeViewEye_;
            const float distance2 = glm::dot(offset, offset);
            if (distance2 < 80.f * 80.f) ++nearby;
            // Radial counts budget successive slices of the existing 8 m
            // camera-depth order. No extra sort or per-instance lists.
            if (groupedDepth && distance2 < 64.f * 64.f) {
                batch.depthEnds[0] += distance2 < 16.f * 16.f;
                batch.depthEnds[1] += distance2 < 32.f * 32.f;
                ++batch.depthEnds[2];
            }
        }
    }
    if (groupedDepth && !indexed) {
        // Keep the streamed upload cap even on frames below the density
        // threshold. Only the count survives, never a previous tree ID.
        for (auto& batch : treeBatches_) {
            const auto limit = std::exchange(batch.previousNearCount, batch.depthEnds.back());
            for (auto& end : batch.depthEnds) end = std::min(end, limit);
        }
    }
    if (!shadowPass) treeStats_.visible = drawn;
    // At a forest edge the distant count can collapse while the same
    // nearby cards still overlap. Only the full pass pays for the skyline.
    const auto minimumNearby = range ? 32u : 24u;
    if (gpuTreesActive_) return depth;
    if (!groupedDepth)
        return drawn >= 2048 && nearby >= 32 ? depth : TreeDepth::None;
    if (nearby >= minimumNearby) return TreeDepth::Grouped;

    // On open streets and above the canopy the nearby masks leave most
    // of the overlapping billboard layers exposed. Reuse the indexed mask
    // pass for large, billboard-dominated views. Dense stands already have
    // cheaper nearby occluders. Keep clipped and streamed lists unchanged.
    // The live pass with a distant cache excludes the farthest cards,
    // while the larger nearby billboards still overlap on screen.
    const auto minimumVisible = staticPass_ == StaticPass::Near ? 1024u : 2048u;
    const auto distant = treeStats_.sideBillboards + treeStats_.topBillboards;
    if (indexed && !range && sky_ && treeCanopyShading_ && drawn >= minimumVisible && distant > drawn / 2)
        return TreeDepth::Full;
    return TreeDepth::None;
}

void Renderer::drawPreparedTrees(TreePass pass, TreeDepth depth, bool depthOnly) {
    if (treeInstances_.empty()) return;
    const bool shadowPass = pass != TreePass::Camera;
    const bool indexed = gpuTreesActive_ || (!shadowPass && indexedTrees_);
    if (indexed) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_BUFFER, treeRecordTexture_);
        glActiveTexture(GL_TEXTURE0);
    }
    if (depth != TreeDepth::None) {
        // Use the same vertex and alpha tests for both draws. Bias the depth
        // away from the camera so the normal strict test still resolves ties
        // in source order and writes the original depth at every leaf.
        if (indexed) {
            const auto& shader = cameraTreeDepthShader();
            bindBasicProgram(shader.program, shader.uniforms);
        } else {
            // The streamed shader can stop at its shadow alpha test. Use
            // the current camera, poses and wind for the actual depth.
            selectTreeShader();
            glUniform1i(instancedLocation_, GL_TRUE);
            glUniform1i(shadowPassLocation_, GL_TRUE);
        }
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(0, sceneReversedDepth ? -8.f : 8.f);
        if (depth == TreeDepth::Grouped) {
            // Finish every nearby asset and card before the next slice.
            for (std::size_t group = 0; group < TreeBatch::depthGroupCount; ++group)
                submitTreeBatches(indexed, pass, group);
        } else submitTreeBatches(indexed, pass);
        treeStats_.depthTriangles = treeStats_.triangles;
        glDisable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(0, 0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (!indexed) glUniform1i(shadowPassLocation_, GL_FALSE);
    }
    if (!depthOnly) {
        if (!shadowPass) selectTreeShader();
        glUniform1i(instancedLocation_, GL_TRUE);
        glUniform1i(treeCanopyLocation_, !shadowPass && treeCanopyShading_);
        submitTreeBatches(indexed, pass);
    }
    glUniform1i(treeBillboardModeLocation_, 0);
    glUniform1i(instancedLocation_, GL_FALSE);
    glUniform1i(treeCanopyLocation_, GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (indexed) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_BUFFER, 0);
        glActiveTexture(GL_TEXTURE0);
    }
    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    if (!shadowPass) selectBasicShader();
}

void Renderer::submitTreeBatches(bool indexed, TreePass pass, std::optional<std::size_t> depthGroup) {
    const bool shadowPass = pass != TreePass::Camera;
    GLint previous = 0;
    GLuint nextCommand = 0;
    if (gpuTreesActive_) {
        glGetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING, &previous);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, gpuTrees_->buffers_[GpuTrees::Commands]);
        const auto depth = !shadowPass && activeBasicProgram_ == indexedTreeDepth_.program;
        nextCommand = gpuTrees_->commandOffset(pass) +
            (depth ? GLuint(gpuTrees_->commands_.size()) : 0);
    }
    for (const auto& batch : treeBatches_) {
        const auto submit = [&](const DrawGPU* single, TreeBillboardMode mode) {
            const auto level = static_cast<std::size_t>(mode);
            const auto& instances = batch.visibleInstances[level];
            const auto& ids = batch.visibleIds[level];
            const auto first = depthGroup && *depthGroup > 0 ? batch.depthEnds[*depthGroup - 1] : 0;
            const auto end = depthGroup ? batch.depthEnds[*depthGroup] : (indexed ? ids.size() : instances.size());
            const auto instanceCount = end - first;
            if (!gpuTreesActive_ && !instanceCount) return;
            // Each LoD group uploads once, shared by its selected card draws.
            if (!gpuTreesActive_) {
                const auto size = static_cast<GLsizeiptr>(instanceCount * (indexed ? sizeof(GLuint) : sizeof(TreeGPUInstance)));
                const void* data = indexed ? static_cast<const void*>(ids.data() + first) : instances.data() + first;
                glBindBuffer(GL_ARRAY_BUFFER, batch.instanceBuffer);
                glBufferData(GL_ARRAY_BUFFER, size, data, GL_STREAM_DRAW);
            }
            glUniform1i(treeBillboardModeLocation_, static_cast<GLint>(mode));
            const auto pivot = batch.billboard ? batch.billboard->topPivot : glm::vec3(0);
            glUniform3fv(treeBillboardPivotLocation_, 1, glm::value_ptr(pivot));
            const auto drawCard = [&](const DrawGPU& draw) {
                const auto& mesh = batch.model.meshes[draw.primitive];
                applyMaterial(batch.model, mesh.material, draw.mirrored);
                if (mode != TreeBillboardMode::Full) {
                    // Shader rotation faces the actual winding toward the eye,
                    // including reflected instances and reflected asset nodes.
                    glEnable(GL_CULL_FACE); glFrontFace(GL_CCW);
                }
                glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(draw.transform));
                glBindVertexArray(indexed ? batch.indexedVaos[draw.primitive] : mesh.vao);
                const auto& cards = batch.cards[draw.primitive];
                const auto range = cards.select(cardShape(batch), mode);
                if (treeWindSpanLocation_ >= 0) {
                    const auto span = range.first > cards.split.first ? cards.canopyY : glm::vec2(0);
                    glUniform2fv(treeWindSpanLocation_,1,glm::value_ptr(span));
                }
                if (gpuTreesActive_) {
                    const auto address = nextCommand++ * sizeof(GpuTrees::Command);
                    glDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, reinterpret_cast<const void*>(address));
                } else {
                    const auto offset = range.first*sizeof(std::uint32_t);
                    glDrawElementsInstanced(GL_TRIANGLES, GLsizei(range.count), GL_UNSIGNED_INT, reinterpret_cast<const void*>(offset),
                                           static_cast<GLsizei>(instanceCount));
                }
                if (!shadowPass) { ++treeStats_.drawCalls; treeStats_.triangles += range.count/3 * instanceCount; }
            };
            if (single) drawCard(*single);
            else for (const auto& draw : batch.draws) drawCard(draw);
        };
        submit(nullptr, TreeBillboardMode::Full);
        if (batch.billboard && !depthGroup) {
            if (gpuTreesActive_ && shadowPass) { nextCommand += 2; continue; }
            submit(&batch.draws[batch.billboard->sideDraw], TreeBillboardMode::Side);
            submit(&batch.draws[batch.billboard->topDraw], TreeBillboardMode::Top);
        }
    }
    if (gpuTreesActive_) glBindBuffer(GL_DRAW_INDIRECT_BUFFER, GLuint(previous));
}

} // namespace viewer
