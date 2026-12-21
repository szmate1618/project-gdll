#include "building_visibility.hpp"
#include "terrain_horizon.hpp"
#include "scenery_occlusion.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>

namespace viewer {
namespace {
// Matches ModelVisibility's alternative identity: a named group under one
// transform. Separate instances must never borrow each other's LoD decisions.
using DetailKey = std::pair<std::string, std::array<float, 16>>;
DetailKey detailKey(const DrawInstance& draw) {
    std::array<float, 16> transform{};
    for (int col = 0; col < 4; ++col) for (int row = 0; row < 4; ++row)
        transform[static_cast<std::size_t>(col * 4 + row)] = draw.transform[col][row];
    return {draw.detailGroup, transform};
}

void advanceLiveRange(BuildingVisibilityState& state, const BuildingVisibilityView& view,
                      const VisibilityIndex& index) {
    const auto& live = *view.liveBatches;
    if (state.revision != index.revision() || state.projectionScale != view.projection[1][1]) {
        state.outsideUntil.assign(index.size(), 0);
        state.revision = index.revision();
        state.projectionScale = view.projection[1][1];
        state.travel = 0;
    } else {
        // The live cylinder follows the capture and the LoD sphere follows
        // the eye. Bound both changes even when one history missed a frame.
        const double cylinder = glm::distance(glm::dvec2(live.center), glm::dvec2(state.live.center)) +
                                std::abs(double(live.radius) - state.live.radius);
        state.travel += std::max(cylinder, glm::distance(glm::dvec3(view.eye), glm::dvec3(state.eye)));
    }
    state.live = live;
    state.eye = view.eye;
}

float outsideMargin(const VisibilityBounds& box, const BuildingBatchDetail& detail,
                    const BuildingVisibilityView& view) {
    const auto& live = *view.liveBatches;
    const auto nearest = glm::clamp(live.center, glm::vec2(box.minimum.x, box.minimum.z),
                                  glm::vec2(box.maximum.x, box.maximum.z));
    float margin = glm::distance(nearest, live.center) - live.radius;
    if (detail.distance > 0) {
        const auto point = glm::clamp(view.eye, detail.bounds.minimum, detail.bounds.maximum);
        margin = std::min(margin, glm::distance(view.eye, point) - buildingDetailRange(detail.distance, view.projection));
    }
    return margin - .05f;
}
} // namespace

BuildingVisibility::BuildingVisibility(const Model& model, const ModelVisibility& source,
                                       const BuildingBatches& fixedExteriors, const BuildingBatches& walls)
    : batches_(fixedExteriors.meshes.size() + walls.meshes.size()), sourceCount_(model.draws.size()) {
    if (fixedExteriors.batchForDraw.size() != sourceCount_ || walls.batchForDraw.size() != sourceCount_ ||
        walls.details.size() != walls.meshes.size())
        throw std::invalid_argument("Building visibility requires matching source/batch populations");
    const VisibilityBounds empty{glm::vec3(std::numeric_limits<float>::max()),
                                 glm::vec3(std::numeric_limits<float>::lowest())};
    for (std::size_t b = 0; b < batches_.size(); ++b) {
        batches_[b].bounds = empty;
        batches_[b].fixedExterior = b < fixedExteriors.meshes.size();
        if (!batches_[b].fixedExterior) batches_[b].detail = walls.details[b - fixedExteriors.meshes.size()];
    }
    std::vector<std::size_t> owner(sourceCount_, noBuildingBatch);
    std::vector<bool> simple(sourceCount_, false);
    std::map<DetailKey, std::size_t> detailOwners;
    for (std::size_t draw = 0; draw < sourceCount_; ++draw) {
        const auto fixedExterior = fixedExteriors.batchForDraw[draw], wall = walls.batchForDraw[draw];
        if (fixedExterior != noBuildingBatch) {
            if (fixedExterior >= fixedExteriors.meshes.size() || wall != noBuildingBatch)
                throw std::invalid_argument("Invalid fixed exterior visibility ownership");
            owner[draw] = fixedExterior;
        } else if (wall != noBuildingBatch) {
            if (wall >= walls.meshes.size()) throw std::invalid_argument("Invalid wall visibility ownership");
            owner[draw] = fixedExteriors.meshes.size() + wall;
            const auto& instance = model.draws[draw];
            if (!instance.detailGroup.empty() && instance.detailDistance > 0) {
                auto inserted = detailOwners.emplace(detailKey(instance), owner[draw]);
                // A group split across materials/cells stays source-selected.
                if (inserted.first->second != owner[draw]) inserted.first->second = noBuildingBatch;
            }
        }
        simple[draw] = owner[draw] != noBuildingBatch;
    }
    for (std::size_t draw = 0; draw < sourceCount_; ++draw) {
        const auto& instance = model.draws[draw];
        if (simple[draw] || instance.detailGroup.empty() || instance.lowDetail || instance.detailDistance == 0) continue;
        const auto it = detailOwners.find(detailKey(instance));
        if (it != detailOwners.end()) owner[draw] = it->second;
    }
    for (std::size_t draw = 0; draw < sourceCount_; ++draw) {
        if (owner[draw] == noBuildingBatch) continue;
        auto& batch = batches_[owner[draw]];
        const auto& bounds = source.drawBounds(draw);
        batch.bounds.minimum = glm::min(batch.bounds.minimum, bounds.minimum);
        batch.bounds.maximum = glm::max(batch.bounds.maximum, bounds.maximum);
        ++batch.count;
        if (simple[draw]) {
            if (batch.simpleCount++ == 0) batch.firstSimple = draw;
        }
    }
    std::size_t count = 0;
    for (auto& batch : batches_) {
        if (!batch.simpleCount) throw std::invalid_argument("Building visibility requires occupied batches");
        batch.first = count;
        count += batch.count;
    }
    members_.resize(count);
    std::vector<std::size_t> offsets(batches_.size(), 0);
    std::vector<VisibilityBounds> bounds;
    bounds.reserve(sourceCount_ - count + batches_.size());
    items_.reserve(bounds.capacity());
    for (std::size_t draw = 0; draw < sourceCount_; ++draw) {
        if (owner[draw] == noBuildingBatch) {
            bounds.push_back(source.drawBounds(draw));
            items_.push_back(draw);
            const auto& instance=model.draws[draw];
            const auto material=model.primitives[instance.primitive].material;
            staticItems_.push_back(instance.horizontalMotionRadius==0 &&
                (material<0 || model.materials[material].alphaMode!="BLEND"));
        } else {
            auto& batch = batches_[owner[draw]];
            members_[batch.first + offsets[owner[draw]]++] = {source.drawBounds(draw), draw, simple[draw]};
        }
    }
    for (std::size_t batch = 0; batch < batches_.size(); ++batch) {
        // Complete source geometry, including facade alternatives and moving
        // panel padding, can extend beyond the nominal 128 m cell.
        bounds.push_back(batches_[batch].bounds);
        items_.push_back(sourceCount_ + batch);
    }
    index_ = VisibilityIndex(bounds);
}

std::vector<int> BuildingVisibility::cameraOwners(const std::vector<int>& drawOwners) const {
    std::vector<int> owners;
    owners.reserve(items_.size());
    for (const auto item : items_)
        owners.push_back(drawOwners.at(item < sourceCount_ ? item : batches_[item - sourceCount_].firstSimple));
    return owners;
}

BuildingVisibilityStats BuildingVisibility::query(const BuildingVisibilityView& view,
                                                  std::vector<std::size_t>& visible,
                                                  BuildingVisibilityState& state) const {
    BuildingVisibilityStats stats;
    if (view.liveSubset) {
        stats.coarse = view.liveSubset->query(view.projectionView, state.coarse);
    } else if (view.scenery && view.scenery->prune() && view.frustumCulling && !view.range && !view.occlusion &&
        view.fixedExteriors && view.walls && view.cacheDistance>0) {
        stats.coarse=index_.queryPruned(view.projectionView,state.coarse,
            [&](const VisibilityBounds& box, const std::size_t* ids, std::size_t count) {
                const auto d=view.eye-glm::clamp(view.eye,box.minimum,box.maximum);
                if (glm::dot(d,d)<view.cacheDistance*view.cacheDistance || !view.scenery->hides(box)) return false;
                // The camera list also feeds the live pass. Never suppress
                // moving/transparent sources or a batch expanding to details.
                for (std::size_t i=0; i<count; ++i) {
                    const auto item=items_[ids[i]];
                    if (item<sourceCount_) {
                        if (!staticItems_[ids[i]]) return false;
                    } else {
                        const auto& batch=batches_[item-sourceCount_];
                        if (!batch.fixedExterior && buildingDetailsNear(batch.detail.bounds,batch.detail.distance,
                                                                       view.eye,view.projection)) return false;
                    }
                }
                ++view.scenery->stats.nodes;
                return true;
            });
    } else if (view.frustumCulling && !view.occlusion && !view.expandedCapture) {
        // Infrequent, widened predictions use the ordinary traversal below
        // so that foreground history follows only the actual camera.
        stats.coarse = state.frustum.query(index_, view.projectionView, view.eye, state.coarse, view.range);
    } else {
        stats.coarse = index_.query(view.occlusion ? view.occlusion->query : view.projectionView, state.coarse,
                                    view.range, view.frustumCulling, &state.temporal);
    }
    const auto frustum = view.frustumCulling ? std::optional<Frustum>(view.projectionView) : std::nullopt;
    const bool trackLive = view.liveBatches && view.fixedExteriors && view.walls;
    if (trackLive) advanceLiveRange(state, view, index_);
    visible.clear();
    for (const auto itemIndex : state.coarse) {
        if (trackLive && state.outsideUntil[itemIndex] > state.travel) continue;
        if (view.occlusion && view.occlusion->hiddenItems && (*view.occlusion->hiddenItems)[itemIndex]) continue;
        if (view.occlusion && frustum && (view.occlusion->cropped || view.occlusion->coneCount)) {
            const auto& bounds=index_.bounds(itemIndex);
            if ((view.occlusion->cropped && !view.occlusion->full && !frustum->intersects(bounds.minimum,bounds.maximum)) ||
                view.occlusion->hides(bounds)) continue;
        }
        const auto item = items_[itemIndex];
        if (item < sourceCount_) {
            visible.push_back(item);
            continue;
        }
        const auto& batch = batches_[item - sourceCount_];
        const bool grouped = batch.fixedExterior ? view.fixedExteriors :
            view.walls && !buildingDetailsNear(batch.detail.bounds, batch.detail.distance, view.eye, view.projection);
        if (grouped && view.liveBatches && !view.liveBatches->intersects(batch.bounds)) {
            if (trackLive)
                state.outsideUntil[itemIndex] = state.travel + outsideMargin(batch.bounds, batch.detail, view);
            continue;
        }
        if (grouped && view.horizon && view.horizon->hides(batch.bounds)) {
            ++stats.hiddenBatches;
            continue;
        }
        const bool contained = batch.count == 1 ||
            ((!frustum || frustum->classify(batch.bounds.minimum, batch.bounds.maximum) == Frustum::Relation::Inside) &&
             (!view.range || view.range->contains(batch.bounds)));
        if (grouped && contained) {
            visible.push_back(batch.firstSimple);
            stats.extraSources += batch.simpleCount - 1;
            stats.skippedDetails += batch.count - batch.simpleCount;
            ++stats.selectedBatches;
            continue;
        }
        std::size_t selected = 0, first = 0;
        for (std::size_t i = batch.first; i < batch.first + batch.count; ++i) {
            const auto& member = members_[i];
            if (!grouped && view.occlusion && view.occlusion->hiddenSources && (*view.occlusion->hiddenSources)[member.source]) continue;
            if (grouped && !member.simple) { ++stats.skippedDetails; continue; }
            if (!contained) {
                ++stats.testedMembers;
                if ((view.range && !view.range->intersects(member.bounds)) ||
                    (frustum && !frustum->intersects(member.bounds.minimum, member.bounds.maximum))) continue;
            }
            if (grouped) { if (selected++ == 0) first = member.source; }
            else visible.push_back(member.source);
        }
        if (grouped && selected) {
            visible.push_back(first);
            stats.extraSources += selected - 1;
            ++stats.selectedBatches;
        }
    }
    return stats;
}

} // namespace viewer
