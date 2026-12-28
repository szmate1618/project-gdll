#include "visibility.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace viewer {
namespace {
// Allow 1 cm for float32 rounding at the clip planes.
constexpr float planeTolerance = 0.01f;

std::uint64_t newRevision() {
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}
}

bool HorizontalVisibilityRange::intersects(const VisibilityBounds& bounds) const {
    const auto nearest = glm::clamp(center, glm::vec2(bounds.minimum.x, bounds.minimum.z),
                                   glm::vec2(bounds.maximum.x, bounds.maximum.z));
    const auto offset = nearest - center;
    return glm::dot(offset, offset) <= radius * radius;
}

bool HorizontalVisibilityRange::contains(const VisibilityBounds& bounds) const {
    const auto offset = glm::max(glm::abs(glm::vec2(bounds.minimum.x, bounds.minimum.z) - center),
                                 glm::abs(glm::vec2(bounds.maximum.x, bounds.maximum.z) - center));
    return glm::dot(offset, offset) <= radius * radius;
}

Frustum::Frustum(const glm::mat4& projectionView) {
    const auto rows = glm::transpose(projectionView);
    planes_ = {rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1], rows[3] - rows[1],
               rows[3] + rows[2], rows[3] - rows[2]};
    for (std::size_t i = 0; i < planes_.size(); ++i) {
        auto& plane = planes_[i];
        const float length = glm::length(glm::vec3(plane));
        if (std::isfinite(length) && length > 0 && std::isfinite(plane.w)) plane /= length;
        else plane = glm::vec4(0, 0, 0, 1); // Degenerate planes cannot safely reject anything.
        absoluteNormals_[i] = {std::abs(plane.x), std::abs(plane.y), std::abs(plane.z)};
    }
}

Frustum::Relation Frustum::classify(const glm::vec3& minimum, const glm::vec3& maximum) const {
    std::size_t testedPlanes = 0, temporalRejects = 0;
    return classify<false>(minimum, maximum, nullptr, testedPlanes, temporalRejects);
}

bool Frustum::intersects(const glm::vec3& minimum, const glm::vec3& maximum) const {
    const float centerX = (minimum.x + maximum.x) * 0.5f;
    const float centerY = (minimum.y + maximum.y) * 0.5f;
    const float centerZ = (minimum.z + maximum.z) * 0.5f;
    const float halfX = (maximum.x - minimum.x) * 0.5f;
    const float halfY = (maximum.y - minimum.y) * 0.5f;
    const float halfZ = (maximum.z - minimum.z) * 0.5f;
    // Match classify's plane order, arithmetic and 1 cm tolerance without
    // computing containment or query statistics for a boolean overlap test.
    const auto* absoluteNormal = absoluteNormals_.data();
    for (const auto& plane : planes_) {
        const auto& normal = *absoluteNormal++;
        const float distance = (plane.x * centerX + plane.y * centerY) + plane.z * centerZ + plane.w;
        const float radius = (normal.x * halfX + normal.y * halfY) + normal.z * halfZ;
        if (distance + radius < -planeTolerance) return false;
    }
    return true;
}

bool Frustum::intersectsSphere(glm::vec3 center, float radius) const {
    const glm::vec4 point(center, 1.f);
    radius += planeTolerance;
    for (const auto& plane : planes_)
        if (glm::dot(plane, point) < -radius) return false;

    // Behind the eye a sphere can cross each plane separately yet miss the
    // view. Only its cap in front of the near plane can touch the image.
    const glm::vec3 nearNormal(planes_[4]);
    const float behind = -glm::dot(planes_[4], point);
    if (behind <= 0.f) return true;
    const float rimSquared = radius * radius - behind * behind;
    for (int i = 0; i < 4; ++i) {
        const float cosine = glm::dot(nearNormal, glm::vec3(planes_[i]));
        // If the sphere's extreme point survives clipping it already passed.
        // Otherwise the furthest point towards this plane is on the cap rim.
        if (behind <= radius * cosine) continue;
        const float distance = glm::dot(planes_[i], point) + behind * cosine;
        if (distance < 0.f && distance * distance > rimSquared * (1.f - cosine * cosine)) return false;
    }
    return true;
}

bool Frustum::intersectsCone(glm::vec3 start, glm::vec3 axis, float length, float baseRadius,
                             float startRadius) const {
    // A plane must exclude both end disks to reject the whole volume.
    for (const auto& plane : planes_) {
        const float tip = glm::dot(plane, glm::vec4(start, 1.f)) + planeTolerance;
        if (tip >= 0.f) continue;
        const float cosine = glm::dot(glm::vec3(plane), axis);
        const float radial2 = std::max(0.f, 1.f - cosine * cosine);
        if (tip * tip <= startRadius * startRadius * radial2) continue;
        const float base = tip + length * cosine;
        if (base < 0.f && base * base > baseRadius * baseRadius * radial2) return false;
    }
    return true;
}

template<bool Temporal>
Frustum::Relation Frustum::classify(const glm::vec3& minimum, const glm::vec3& maximum,
                                   std::uint8_t* lastRejectingPlane, std::size_t& testedPlanes,
                                   std::size_t& temporalRejects) const {
    const auto center = (minimum + maximum) * 0.5f;
    const auto halfSize = (maximum - minimum) * 0.5f;
    bool inside = true;
    // Swap the previous rejecting plane to the front. Every plane is still
    // evaluated at most once; accepted hints never skip the remaining planes.
    unsigned preferred = 0;
    if constexpr (Temporal) preferred = *lastRejectingPlane;
    for (unsigned test = 0; test < planes_.size(); ++test) {
        unsigned planeIndex = test;
        if constexpr (Temporal) planeIndex = test == 0 ? preferred : (test == preferred ? 0 : test);
        const auto& plane = planes_[planeIndex];
        const auto normal = glm::vec3(plane);
        const float distance = glm::dot(normal, center) + plane.w;
        const float radius = glm::dot(glm::abs(normal), halfSize);
        if (distance + radius < -planeTolerance) {
            testedPlanes += test + 1;
            if constexpr (Temporal) {
                if (test == 0) ++temporalRejects;
                *lastRejectingPlane = static_cast<std::uint8_t>(planeIndex);
            }
            return Relation::Outside;
        }
        if (distance - radius < planeTolerance) inside = false;
    }
    testedPlanes += planes_.size();
    return inside ? Relation::Inside : Relation::Intersecting;
}

VisibilityIndex::VisibilityIndex(const std::vector<VisibilityBounds>& bounds)
    : bounds_(bounds), revision_(newRevision()) {
    for (const auto& bound : bounds_) for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(bound.minimum[axis]) || !std::isfinite(bound.maximum[axis]) ||
            bound.minimum[axis] > bound.maximum[axis]) {
            throw std::runtime_error("Visibility requires finite, ordered bounds");
        }
    }
    leafForInstance_.resize(bounds_.size());
    order_.resize(bounds_.size());
    std::iota(order_.begin(), order_.end(), std::size_t{0});
    if (!bounds_.empty()) build(0, bounds_.size());
}

std::size_t VisibilityIndex::build(std::size_t first, std::size_t count) {
    VisibilityBounds bounds{glm::vec3(std::numeric_limits<float>::max()),
                            glm::vec3(std::numeric_limits<float>::lowest())};
    for (std::size_t offset = first; offset < first + count; ++offset) {
        bounds.minimum = glm::min(bounds.minimum, bounds_[order_[offset]].minimum);
        bounds.maximum = glm::max(bounds.maximum, bounds_[order_[offset]].maximum);
    }
    const auto index = nodes_.size();
    nodes_.push_back({bounds, first, count, 0, 0});
    if (count <= leafCapacity) {
        for (std::size_t offset = first; offset < first + count; ++offset) leafForInstance_[order_[offset]] = index;
        return index;
    }
    const auto extent = bounds.maximum - bounds.minimum;
    int axis = extent.y > extent.x ? 1 : 0;
    if (extent.z > extent[axis]) axis = 2;
    const auto middle = first + count / 2;
    std::nth_element(order_.begin() + first, order_.begin() + middle, order_.begin() + first + count,
                     [this, axis](std::size_t a, std::size_t b) {
        const float ca = bounds_[a].minimum[axis] + bounds_[a].maximum[axis];
        const float cb = bounds_[b].minimum[axis] + bounds_[b].maximum[axis];
        return ca != cb ? ca < cb : a < b;
    });
    const auto left = build(first, middle - first);
    const auto right = build(middle, first + count - middle);
    nodes_[index].left = left;
    nodes_[index].right = right;
    nodes_[left].parent = index;
    nodes_[right].parent = index;
    return index;
}

VisibilityStats VisibilityIndex::queryPruned(const glm::mat4& projectionView,
        std::vector<std::size_t>& visible, const Prune& prune) const {
    visible.clear();
    VisibilityStats stats;
    const Frustum frustum(projectionView);
    if (!nodes_.empty()) visit<false,true>(0,&frustum,nullptr,visible,stats,nullptr,nullptr,&prune);
    return stats;
}

template<bool PlaneHints, bool Pruning, bool Filtered>
void VisibilityIndex::visit(std::size_t index, const Frustum* frustum, const HorizontalVisibilityRange* range,
                            std::vector<std::size_t>& visible, VisibilityStats& stats,
                            VisibilityQueryState* temporal, const VisibilityBounds* region, const Prune* prune,
                            const VisibilitySubset* subset) const {
    if constexpr (Filtered) {
        if (!subset->rows_[index].count) return;
    }
    const auto& node = nodes_[index];
    ++stats.testedNodes;
    const auto overlaps = [&](const VisibilityBounds& bounds) {
        return !region || (glm::all(glm::lessThanEqual(bounds.minimum,region->maximum)) &&
                           glm::all(glm::greaterThanEqual(bounds.maximum,region->minimum)));
    };
    if (!overlaps(node.bounds)) return;
    const bool contained = !region || (glm::all(glm::greaterThanEqual(node.bounds.minimum,region->minimum)) &&
                                      glm::all(glm::lessThanEqual(node.bounds.maximum,region->maximum)));
    if (range && !range->intersects(node.bounds)) return;
    std::uint8_t* nodePlane = nullptr;
    if constexpr (PlaneHints) nodePlane = &temporal->nodePlanes_[index];
    const auto relation = frustum ? frustum->classify<PlaneHints>(node.bounds.minimum, node.bounds.maximum,
        nodePlane, stats.testedPlanes, stats.temporalRejects) : Frustum::Relation::Inside;
    if (relation == Frustum::Relation::Outside) return;
    if constexpr (Pruning) {
        if ((*prune)(node.bounds,order_.data()+node.first,node.count)) return;
        // An inside node can still contain several separately hidden streets.
        if (relation==Frustum::Relation::Inside) frustum=nullptr;
    }
    const bool complete = !Filtered || subset->rows_[index].count == node.count;
    if (complete && (!Pruning || !node.left) && relation == Frustum::Relation::Inside &&
        contained && (!range || range->contains(node.bounds))) {
        visible.insert(visible.end(), order_.begin() + node.first, order_.begin() + node.first + node.count);
    } else if (node.left != 0) {
        if constexpr (Filtered) {
            if (relation == Frustum::Relation::Inside) frustum = nullptr;
        }
        visit<PlaneHints, Pruning, Filtered>(node.left, frustum, range, visible, stats, temporal, region, prune, subset);
        visit<PlaneHints, Pruning, Filtered>(node.right, frustum, range, visible, stats, temporal, region, prune, subset);
    } else {
        const auto* ids = order_.data() + node.first;
        std::size_t count = node.count;
        std::size_t selected[leafCapacity];
        if constexpr (Filtered) {
            if (!complete) {
                count = 0;
                const auto mask = subset->rows_[index].mask;
                for (std::size_t i = 0; i < node.count; ++i)
                    if (mask & (std::uint32_t{1} << i)) selected[count++] = ids[i];
                ids = selected;
            }
        }
        auto* hints = PlaneHints ? temporal->instancePlanes_.data() : nullptr;
        stats.testedInstances += count;
        const auto first = frustum && !region && count >= 8
            ? testPackets(*frustum, range, ids, count, hints, visible, stats) : 0;
        for (std::size_t i = first; i < count; ++i) {
            const auto instance = ids[i];
            const auto& box = bounds_[instance];
            if (!overlaps(box) || (range && !range->intersects(box))) continue;
            if (!frustum || frustum->classify<PlaneHints>(box.minimum, box.maximum,
                    hints ? hints + instance : nullptr, stats.testedPlanes, stats.temporalRejects) != Frustum::Relation::Outside)
                visible.push_back(instance);
        }
    }
}

bool VisibilityIndex::update(std::size_t instance, const VisibilityBounds& bounds) {
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(bounds.minimum[axis]) || !std::isfinite(bounds.maximum[axis]) || bounds.minimum[axis] > bounds.maximum[axis])
            throw std::runtime_error("Visibility requires finite, ordered bounds");
    auto& old = bounds_.at(instance);
    if (old.minimum == bounds.minimum && old.maximum == bounds.maximum) return false;
    revision_ = newRevision();
    old = bounds;
    auto index = leafForInstance_.at(instance);
    auto& leaf = nodes_[index];
    leaf.bounds = bounds_[order_[leaf.first]];
    for (std::size_t i = leaf.first + 1; i < leaf.first + leaf.count; ++i) {
        leaf.bounds.minimum = glm::min(leaf.bounds.minimum, bounds_[order_[i]].minimum);
        leaf.bounds.maximum = glm::max(leaf.bounds.maximum, bounds_[order_[i]].maximum);
    }
    while (index != 0) {
        index = nodes_[index].parent;
        auto& node = nodes_[index];
        const auto& a = nodes_[node.left].bounds;
        const auto& b = nodes_[node.right].bounds;
        const VisibilityBounds next{glm::min(a.minimum,b.minimum), glm::max(a.maximum,b.maximum)};
        if (node.bounds.minimum == next.minimum && node.bounds.maximum == next.maximum) break;
        node.bounds = next;
    }
    return true;
}

VisibilityStats VisibilityIndex::query(const glm::mat4& projectionView, const VisibilityBounds& region,
                                        std::vector<std::size_t>& visible) const {
    visible.clear();
    VisibilityStats stats;
    const Frustum frustum(projectionView);
    if (!nodes_.empty()) visit<false>(0, &frustum, nullptr, visible, stats, nullptr, &region);
    return stats;
}

VisibilityStats VisibilityIndex::query(const glm::mat4& projectionView,
                                        std::vector<std::size_t>& visible,
                                        const HorizontalVisibilityRange* range, bool frustumCulling,
                                        VisibilityQueryState* temporal) const {
    visible.clear();
    return appendQuery(projectionView, visible, range, frustumCulling, temporal);
}

void VisibilityIndex::visit(std::size_t index, const VisibilityBounds& region,
                            std::vector<std::size_t>& visible, VisibilityStats& stats) const {
    const auto overlaps = [&region](const VisibilityBounds& bounds) {
        return glm::all(glm::lessThanEqual(bounds.minimum, region.maximum)) &&
               glm::all(glm::greaterThanEqual(bounds.maximum, region.minimum));
    };
    const auto& node = nodes_[index];
    ++stats.testedNodes;
    if (!overlaps(node.bounds)) return;
    if (node.left != 0) {
        visit(node.left, region, visible, stats);
        visit(node.right, region, visible, stats);
    } else for (std::size_t offset = node.first; offset < node.first + node.count; ++offset) {
        const auto instance = order_[offset];
        ++stats.testedInstances;
        if (overlaps(bounds_[instance])) visible.push_back(instance);
    }
}

VisibilityStats VisibilityIndex::query(const VisibilityBounds& region,
                                      std::vector<std::size_t>& visible) const {
    visible.clear();
    VisibilityStats stats;
    if (!nodes_.empty()) visit(0, region, visible, stats);
    return stats;
}

VisibilityStats VisibilityIndex::appendQuery(const glm::mat4& projectionView,
                                            std::vector<std::size_t>& visible,
                                            const HorizontalVisibilityRange* range, bool frustumCulling,
                                            VisibilityQueryState* temporal) const {
    VisibilityStats stats;
    if (nodes_.empty()) return stats;
    if (!frustumCulling) {
        visit<false>(0, nullptr, range, visible, stats, nullptr);
        return stats;
    }
    const Frustum frustum(projectionView);
    if (!temporal) {
        visit<false>(0, &frustum, range, visible, stats, nullptr);
        return stats;
    }
    bool coherent = true;
    if (temporal->initialized_) {
        // World-space planes are normalized, so offsets are in meters.
        // Cuts, teleports and large projection changes use cheaper fixed order.
        constexpr float minimumNormalDot = 0.98480775f; // cos(10 degrees)
        constexpr float maximumOffsetChange = 25.0f;
        for (std::size_t i = 0; i < frustum.planes_.size(); ++i) {
            const auto& current = frustum.planes_[i];
            const auto& previous = temporal->previousPlanes_[i];
            // Also handles unchanged degenerate planes (e.g. infinite far).
            if (current == previous) continue;
            if (glm::dot(glm::vec3(current), glm::vec3(previous)) < minimumNormalDot ||
                std::abs(current.w - previous.w) > maximumOffsetChange) {
                coherent = false;
                break;
            }
        }
    }
    temporal->previousPlanes_ = frustum.planes_;
    temporal->initialized_ = true;
    if (!coherent) {
        visit<false>(0, &frustum, range, visible, stats, nullptr);
        return stats;
    }
    temporal->nodePlanes_.resize(nodes_.size(), 0);
    temporal->instancePlanes_.resize(bounds_.size(), 0);
    visit<true>(0, &frustum, range, visible, stats, temporal);
    return stats;
}

VisibilitySubset::VisibilitySubset(const VisibilityIndex& index, const std::vector<int>& owners)
    : index_(&index), rows_(index.nodes_.size()) {
    if (owners.size() != index.size()) throw std::invalid_argument("Visibility owner count mismatch");
    for (std::size_t n = 0; n < rows_.size(); ++n) {
        const auto& node = index.nodes_[n];
        if (node.left) continue;
        for (std::size_t i = 0; i < node.count; ++i) {
            const auto bit = std::uint32_t{1} << i;
            const auto owner = owners[index.order_[node.first + i]];
            if (owner < 0) {
                rows_[n].mask |= bit;
                adjust(n, 1, true);
            } else {
                if (std::size_t(owner) >= groups_.size()) groups_.resize(std::size_t(owner) + 1);
                auto& slots = groups_[owner];
                if (slots.empty() || slots.back().leaf != n) slots.push_back({n, 0, 0});
                slots.back().mask |= bit;
                ++slots.back().count;
            }
        }
    }
}

void VisibilitySubset::adjust(std::size_t n, std::size_t amount, bool add) {
    for (;;) {
        if (add) rows_[n].count += amount;
        else rows_[n].count -= amount;
        if (n == 0) return;
        n = index_->nodes_[n].parent;
    }
}

void VisibilitySubset::setEnabled(int owner, bool enabled) {
    if (owner < 0 || std::size_t(owner) >= groups_.size()) return;
    for (const auto& slot : groups_[owner]) {
        auto& mask = rows_[slot.leaf].mask;
        if (bool(mask & slot.mask) == enabled) continue;
        mask ^= slot.mask;
        adjust(slot.leaf, slot.count, enabled);
    }
}

VisibilityStats VisibilitySubset::query(const glm::mat4& projectionView, std::vector<std::size_t>& visible) const {
    visible.clear();
    VisibilityStats stats;
    const Frustum frustum(projectionView);
    if (!rows_.empty()) index_->visit<false, false, true>(0, &frustum, nullptr, visible, stats, nullptr, nullptr, nullptr, this);
    return stats;
}
} // namespace viewer
