#include "renderer.hpp"
#include "scenery_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace viewer {

void Renderer::prepareStaticChunks(std::size_t index, const Model& model) {
    const auto& draw = model.draws[index];
    const auto& mesh = model.primitives[draw.primitive];
    // Older maps can lack the terrain-overlay flag on roads and railways.
    const bool cullDirect = sceneDraws_[index].terrain || draw.fence || draw.terrainOverlay ||
                            sceneDraws_[index].road || draw.name.rfind("railways_", 0) == 0;
    struct Cell {
        VisibilityBounds bounds{glm::vec3(std::numeric_limits<float>::max()),
                                glm::vec3(std::numeric_limits<float>::lowest())};
        std::vector<std::uint32_t> indices;
        std::vector<GLsizei> runStarts;
    };
    std::map<std::pair<int, int>, Cell> cells;
    const Cell* previous = nullptr;
    for (std::size_t first = 0; first + 2 < mesh.indices.size(); first += 3) {
        glm::vec3 points[3];
        for (int v = 0; v < 3; ++v)
            points[v] = glm::vec3(draw.transform * glm::vec4(mesh.vertices[mesh.indices[first + v]].position, 1));
        const auto center = (points[0] + points[1] + points[2]) / 3.0f;
        auto& cell = cells[{static_cast<int>(std::floor(center.x / 128)), static_cast<int>(std::floor(center.z / 128))}];
        if (cullDirect && previous != &cell) cell.runStarts.push_back(static_cast<GLsizei>(first));
        previous = &cell;
        // A triangle can cross several cells. Its full bounds decide visibility.
        for (int v = 0; v < 3; ++v) {
            cell.bounds.minimum = glm::min(cell.bounds.minimum, points[v]);
            cell.bounds.maximum = glm::max(cell.bounds.maximum, points[v]);
            cell.indices.push_back(mesh.indices[first + v]);
        }
    }
    if (cells.empty()) return;
    staticChunks_[index] = std::make_unique<StaticChunks>();
    auto& chunks = *staticChunks_[index];
    std::vector<std::uint32_t> indices;
    indices.reserve(mesh.indices.size());
    std::vector<VisibilityBounds> bounds;
    for (const auto& entry : cells) {
        const auto& cell = entry.second;
        const auto extent = cell.bounds.maximum - cell.bounds.minimum;
        chunks.maxHorizontalSpan = std::max(chunks.maxHorizontalSpan, glm::length(glm::dvec2(extent.x,extent.z)));
        const auto id = static_cast<std::uint32_t>(chunks.chunks.size());
        for (const auto first : cell.runStarts) chunks.sourceRuns.push_back({first, id});
        chunks.chunks.push_back({cell.bounds, static_cast<GLsizei>(cell.indices.size()), indices.size() * sizeof(std::uint32_t)});
        bounds.push_back(cell.bounds);
        indices.insert(indices.end(), cell.indices.begin(), cell.indices.end());
    }
    std::sort(chunks.sourceRuns.begin(), chunks.sourceRuns.end(),
              [](const SourceRun& a, const SourceRun& b) { return a.firstIndex < b.firstIndex; });
    chunks.visibility = VisibilityIndex(bounds);
    // The cache draws entire cell ranges from this buffer. Both paths use the
    // original vertices. Binding as an array buffer leaves the source VAO intact.
    glGenBuffers(1, &chunks.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, chunks.buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)),
                 indices.data(), GL_STATIC_DRAW);
}

void Renderer::StaticChunks::addRange(GLsizei count, std::size_t byteOffset) {
    counts.push_back(count);
    offsets.push_back(reinterpret_cast<const void*>(byteOffset));
}

void Renderer::selectSourceRanges(StaticChunks& chunks, GLsizei endIndex) {
    selectedChunks_.assign(chunks.chunks.size(), 0);
    for (const auto id : chunks.visible) selectedChunks_[id] = 1;
    // Keep overlapping, coplanar road triangles in their authored depth-tie
    // order. Adjacent visible cells can share a single original index range.
    GLsizei first = -1;
    for (const auto& run : chunks.sourceRuns) {
        if (selectedChunks_[run.chunk]) {
            if (first < 0) first = run.firstIndex;
        } else if (first >= 0) {
            chunks.addRange(run.firstIndex - first, std::size_t(first) * sizeof(std::uint32_t));
            first = -1;
        }
    }
    if (first >= 0) chunks.addRange(endIndex - first, std::size_t(first) * sizeof(std::uint32_t));
}

void Renderer::selectStaticChunks(std::size_t index, const glm::mat4& projectionView, bool cull) {
    auto& chunks = *staticChunks_[index];
    chunks.counts.clear();
    chunks.offsets.clear();
    chunks.originalOrder = staticPass_ == StaticPass::All && !atlasActive_;
    const auto count = model_.meshes[sceneDraws_[index].primitive].count;
    if (chunks.originalOrder && !cull) {
        chunks.addRange(count, 0);
        return;
    }
    const bool collectNear = shareChunkSelection_ && staticPass_ == StaticPass::Far;
    const bool reuseNear = shareChunkSelection_ && staticPass_ == StaticPass::Near;
    if (collectNear) chunks.nearVisible.clear();
    if (!reuseNear) {
        const auto select = [&](const HorizontalVisibilityRange* range) {
            // Only reuse the visibility of the geometry feeding the cache.
            // Image reprojection and the exact near/far split are unchanged.
            if (staticPass_ == StaticPass::All || chunks.visibility.size() < 128 ||
                (staticPass_ == StaticPass::Far && distantCache_->stats.expanded)) {
                chunks.visibility.query(projectionView, chunks.visible, range);
                return;
            }
            chunks.cameraFrustum.query(chunks.visibility, projectionView, treeViewEye_, chunks.visible, range);
        };
        if (const auto* live = atlasActive_ ? atlas_->chunks(index) : nullptr) {
            live->query(projectionView, chunks.visible);
        } else if (staticPass_ == StaticPass::Near && !sceneryOcclusion_ && !forestVisibilityRange()) {
            // The live sphere lies inside this cylinder. Anchor it to the
            // capture as the camera moves. keepStaticBounds does the 3D test.
            const auto eye = distantCache_->origin();
            const HorizontalVisibilityRange live{{eye.x, eye.z}, distantSceneDistance_};
            select(&live);
        } else if (staticPass_ == StaticPass::Near && sceneryOcclusion_ && !forestVisibilityRange()) {
            // Every live chunk intersects this cube. The per-chunk test below
            // still uses the spherical split around the captured rectangle.
            const auto eye = distantCache_->origin();
            const glm::vec3 radius(distantSceneDistance_);
            chunks.visibility.query(projectionView, {eye - radius, eye + radius}, chunks.visible);
        } else {
            select(forestVisibilityRange());
        }
    }
    const auto& visible = reuseNear ? chunks.nearVisible : chunks.visible;
    if (visible.empty()) return;
    if (chunks.originalOrder) {
        if (visible.size() == chunks.chunks.size()) chunks.addRange(count, 0);
        else selectSourceRanges(chunks, count);
    } else {
        for (const auto id : visible) {
            const auto& chunk = chunks.chunks[id];
            if (!reuseNear && !keepStaticBounds(chunk.bounds)) {
                if (collectNear) chunks.nearVisible.push_back(id);
                continue;
            }
            if (collectNear && partitionedScenery_ && hiddenScenery(chunk.bounds)) continue;
            chunks.addRange(chunk.count, chunk.offset);
        }
    }
}

bool Renderer::drawSelectedChunks(std::size_t index) {
    const auto& chunks = *staticChunks_[index];
    if (chunks.counts.empty()) return false;
    const auto& mesh = bindSceneMesh(sceneDraws_[index]);
    if (!chunks.originalOrder) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, chunks.buffer);
    if (chunks.counts.size() == 1)
        glDrawElements(GL_TRIANGLES, chunks.counts.front(), GL_UNSIGNED_INT, chunks.offsets.front());
    else
        glMultiDrawElements(GL_TRIANGLES, chunks.counts.data(), GL_UNSIGNED_INT,
                            chunks.offsets.data(), static_cast<GLsizei>(chunks.counts.size()));
    if (!chunks.originalOrder) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    return true;
}

} // namespace viewer
