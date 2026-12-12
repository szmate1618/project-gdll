#include "scenery_atlas.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
void include(VisibilityBounds& bounds, const VisibilityBounds& child) {
    bounds.minimum = glm::min(bounds.minimum, child.minimum);
    bounds.maximum = glm::max(bounds.maximum, child.maximum);
}
} // namespace

void SceneryAtlas::groupGeometry(const Renderer& r) {
    // The grid determines ownership only. Selection, projection and distance
    // use the union of complete geometry, including members across cell edges.
    std::map<std::pair<int, int>, int> cells;
    const auto assign = [&](const VisibilityBounds& bounds, std::size_t triangles) {
        const auto center = (bounds.minimum + bounds.maximum) * .5f;
        const auto cell = std::make_pair(int(std::floor(center.x / 512)), int(std::floor(center.z / 512)));
        const auto inserted = cells.emplace(cell, int(groups_.size()));
        const int id = inserted.first->second;
        if (inserted.second) {
            groups_.emplace_back();
            groups_.back().bounds = bounds;
        } else include(groups_[id].bounds, bounds);
        groups_[id].triangles += triangles;
        return id;
    };

    std::vector<int> owners(r.sceneDraws_.size(), -1);
    std::vector<int> fixed(r.fixedExteriorRanges_.size(), -1), walls(r.wallRanges_.size(), -1);
    for (std::size_t i = 0; i < owners.size(); ++i) {
        const auto exterior = r.fixedExteriorBatchForDraw_[i], wall = r.wallBatchForDraw_[i];
        if (exterior != noBuildingBatch || wall != noBuildingBatch) {
            const bool isWall = wall != noBuildingBatch;
            int& id = isWall ? walls[wall] : fixed[exterior];
            if (id < 0) {
                const auto& range = isWall ? r.wallRanges_[wall] : r.fixedExteriorRanges_[exterior];
                auto bounds = isWall ? r.wallCacheBounds_[wall] : r.fixedExteriorCacheBounds_[exterior];
                if (isWall && r.wallBatchDetails_[wall].distance > 0) include(bounds, r.wallBatchDetails_[wall].bounds);
                id = assign(bounds, range.count / 3);
                auto& group = groups_[id];
                group.buildings.push_back(range);
                if (isWall) group.detailDistance = std::max(group.detailDistance, r.wallBatchDetails_[wall].distance);
            }
            owners[i] = id;
        } else if (r.staticCacheable_[i] && r.sceneVisibility_.detailDistance(i) == 0) {
            if (const auto& chunks = r.staticChunks_[i]) {
                std::vector<int> chunkOwners;
                for (const auto& chunk : chunks->chunks) {
                    const int id = assign(chunk.bounds, chunk.count / 3);
                    groups_[id].sources.push_back({i, int(chunkOwners.size())});
                    chunkOwners.push_back(id);
                }
                chunks_.try_emplace(i, chunks->visibility, chunkOwners);
            } else {
                const auto& mesh = r.model_.meshes[r.sceneDraws_[i].primitive];
                owners[i] = assign(r.sceneVisibility_.drawBounds(i), mesh.count / 3);
                groups_[owners[i]].sources.push_back({i, -1});
            }
        }
    }
    if (r.buildingVisibility_.empty()) town_.emplace(r.sceneVisibility_.index(), owners);
    else {
        const auto& index = r.buildingVisibility_.cameraIndex();
        owners = r.buildingVisibility_.cameraOwners(owners);
        for (std::size_t i = 0; i < owners.size(); ++i)
            if (owners[i] >= 0) include(groups_[owners[i]].bounds, index.bounds(i));
        town_.emplace(index, owners);
    }
    if (!r.treeInstances_.empty()) {
        const auto& trees = r.treeBillboardsForFrame_ ? r.treeVisibility_ : r.treeAuthoredVisibility_;
        owners.clear();
        for (const auto tree : trees.ordinaryTrees()) {
            const int id = assign(r.treeCacheBounds_[tree], 4);
            auto& group = groups_[id];
            group.trees.push_back(tree);
            group.detailDistance = std::max(group.detailDistance, r.treeBillboardDistance_);
            owners.push_back(id);
        }
        trees_.emplace(trees.ordinaryIndex(), owners);
    }
    // A forest switches as a unit. Detailed patch trees always stay live.
    owners.clear();
    for (const auto& patch : r.forestPatches_) {
        owners.push_back(int(groups_.size()));
        auto& group = groups_.emplace_back();
        group.bounds = patch.bounds;
        group.patch = int(owners.size() - 1);
    }
    for (std::size_t i = 0; i < r.forestBatches_.size(); ++i) {
        for (const auto& range : r.forestBatches_[i].ranges) {
            auto& group = groups_[owners[range.patch]];
            group.forest.push_back({i, range.firstIndex, range.indexCount});
            group.triangles += range.indexCount / 3;
        }
    }
    forests_.emplace(r.forestVisibility_, owners);
    std::vector<VisibilityBounds> bounds;
    for (const auto& group : groups_) bounds.push_back(group.bounds);
    index_ = VisibilityIndex(bounds);
}

const VisibilitySubset* SceneryAtlas::chunks(std::size_t source) const {
    const auto it = chunks_.find(source);
    return it == chunks_.end() ? nullptr : &it->second;
}

void SceneryAtlas::setLive(int id, bool live) {
    if (groups_[id].live == live) return;
    groups_[id].live = live;
    town_->setEnabled(id, live);
    if (trees_) trees_->setEnabled(id, live);
    forests_->setEnabled(id, live);
    for (auto& entry : chunks_) entry.second.setEnabled(id, live);
}

void SceneryAtlas::drawGroup(Renderer& r, const Group& group, const Capture& capture) {
    auto& calls = r.distantStats_.drawCalls;
    const auto matrices = [&] {
        glUniformMatrix4fv(r.viewLocation_, 1, GL_FALSE, glm::value_ptr(capture.view));
        glUniformMatrix4fv(r.projectionLocation_, 1, GL_FALSE, glm::value_ptr(capture.projection));
        glUniform1i(r.instancedLocation_, GL_FALSE);
        glUniform1i(r.animatedLocation_, GL_FALSE);
    };
    if (!group.sources.empty() || !group.buildings.empty()) {
        r.selectTownShader();
        matrices();
        bool wetShader = false;
        for (const auto& source : group.sources) {
            const bool wet = r.wetAsphalt_ && r.weather_.roadWetness > 0 &&
                             std::binary_search(r.asphaltSources_.begin(), r.asphaltSources_.end(), source.draw);
            if (wet != wetShader) {
                if (wet) r.selectWetAsphaltShader();
                else r.selectTownShader();
                matrices();
                wetShader = wet;
            }
            const auto& draw = r.sceneDraws_[source.draw];
            if (source.chunk < 0) r.draw(draw);
            else {
                const auto& chunks = *r.staticChunks_[source.draw];
                const auto& chunk = chunks.chunks[source.chunk];
                const auto& mesh = r.bindSceneMesh(draw);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, chunks.buffer);
                glDrawElements(GL_TRIANGLES, chunk.count, GL_UNSIGNED_INT, reinterpret_cast<const void*>(chunk.offset));
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
            }
            ++calls;
        }
        if (wetShader) r.selectTownShader();
        for (const auto& range : group.buildings) calls += r.queueBuildingDraw(range);
        calls += r.flushBuildingDraws();
    }
    if (!group.trees.empty()) {
        r.selectTreeShader();
        matrices();
        r.visibleTrees_ = group.trees;
        r.drawTrees(capture.projection * capture.view, false, r.cameraVisibility_, nullptr, true);
        calls += r.treeStats_.drawCalls;
    }
    if (!group.forest.empty()) {
        r.selectBasicShader(true);
        matrices();
        glUniformMatrix4fv(r.modelLocation_, 1, GL_FALSE, glm::value_ptr(glm::mat4(1)));
        glUniformMatrix3fv(r.normalLocation_, 1, GL_FALSE, glm::value_ptr(glm::mat3(1)));
        for (const auto& range : group.forest) {
            const auto& mesh = r.forestModel_.meshes[range.mesh];
            r.applyMaterial(r.forestModel_, mesh.material, false);
            glBindVertexArray(mesh.vao);
            glDrawElements(GL_TRIANGLES, GLsizei(range.count), GL_UNSIGNED_INT,
                           reinterpret_cast<const void*>(range.first * sizeof(std::uint32_t)));
            ++calls;
        }
    }
}
} // namespace viewer
