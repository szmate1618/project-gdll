#include "forest_tree_visibility.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
// One unit of plane travel covers either a unit change of normal or this
// many metres of translation. The choice affects reuse, never visibility.
constexpr float scale = 40.f;
constexpr int farPlane = 5;
}

void TreeFrustumCache::advance(const Frustum& frustum, glm::vec3 eye,
                               const HorizontalVisibilityRange* range) {
    const auto& far = frustum.planes_[farPlane];
    const auto distance = [&](glm::vec3 p) { return glm::dot(glm::vec3(far), p) + far.w; };
    if (patches_.empty() || glm::distance(eye, anchor_) > scale ||
        (farRadius_ > 0 && distance(anchor_) < farRadius_)) {
        anchor_ = eye;
        // The extracted far plane can jitter as nearly equal matrix rows
        // cancel. Certify the ball around the anchor that it cannot clip.
        // Branches beyond that ball still test the actual far plane.
        farRadius_ = distance(eye) > scale ? distance(eye) * .5f : 0.f;
        for (auto& patch : patches_)
            std::fill(patch.branches.begin(), patch.branches.end(), Branch{});
        planeTravel_ = rangeTravel_ = 0;
    } else {
        double step = 0;
        for (int i = 0; i < (farRadius_ > 0 ? farPlane : 6); ++i) {
            const auto delta = glm::dvec4(frustum.planes_[i]) - glm::dvec4(planes_[i]);
            const auto n = glm::dvec3(delta);
            const double offset = glm::dot(n, glm::dvec3(anchor_)) + delta.w;
            step = std::max({step, glm::length(n), std::abs(offset) / scale});
        }
        planeTravel_ += step;
        // A full capture omits the range. Resume at the last bounded
        // query's center and radius when we return to the foreground.
        if (range)
            rangeTravel_ += glm::distance(glm::dvec2(range->center), glm::dvec2(range_.center)) +
                            std::abs(double(range->radius) - range_.radius);
    }
    planes_ = frustum.planes_;
    if (range) range_ = *range;
}

void TreeFrustumCache::classifyPlanes(const VisibilityBounds& box, Branch& branch) const {
    const auto center = (box.minimum + box.maximum) * .5f;
    const auto extent = (box.maximum - box.minimum) * .5f;
    const float reach = glm::length(glm::abs(center - anchor_) + extent);
    // For any point p in this branch, a plane's signed distance changes
    // by at most step * (scale + |p - anchor|). Keep the 1 cm frustum
    // tolerance and floating-point roundoff inside the uncertain band.
    const float inverse = 1.f / (scale + reach);
    const float guard = .02f + 1.e-5f * (glm::length(glm::abs(center) + extent) + glm::length(anchor_));
    constexpr float unbounded = std::numeric_limits<float>::infinity();
    float outside = -unbounded, inside = unbounded, second = unbounded;
    std::uint8_t nearest = 0;
    for (std::uint8_t i = 0; i < planes_.size(); ++i) {
        const auto n = glm::vec3(planes_[i]);
        const float h = glm::dot(n, center) + planes_[i].w;
        const float radius = glm::dot(glm::abs(n), extent);
        float slack = (h - radius - guard) * inverse;
        if (i == farPlane && farRadius_ > 0) {
            if (reach + guard < farRadius_) continue;
            slack = -unbounded;
        } else outside = std::max(outside, (-h - radius - guard) * inverse);
        if (slack < inside) {
            second = inside;
            inside = slack;
            nearest = i;
        } else second = std::min(second, slack);
    }
    if (outside > 0) {
        branch.plane = Outside;
        branch.planeLimit = planeTravel_ + outside;
    } else if (inside > 0) {
        branch.plane = Inside;
        branch.planeLimit = planeTravel_ + inside;
    } else {
        // A mixed branch always descends or tests its trees. Delay trying
        // to collapse it again, but never skip a second plane past its limit.
        const float retry = std::max(.06f, std::min(-inside, -outside));
        branch.plane = second > 0 ? nearest : std::uint8_t(All);
        branch.planeLimit = planeTravel_ + (second > 0 ? std::min(second, retry) : retry);
    }
}

void TreeFrustumCache::classifyRange(const VisibilityBounds& box, Branch& branch) const {
    const glm::vec2 lo{box.minimum.x, box.minimum.z}, hi{box.maximum.x, box.maximum.z};
    const auto nearest = glm::clamp(range_.center, lo, hi);
    const auto farthest = glm::max(glm::abs(lo - range_.center), glm::abs(hi - range_.center));
    const float outside = glm::distance(nearest, range_.center) - range_.radius - .05f;
    const float inside = range_.radius - glm::length(farthest) - .05f;
    branch.radial = outside > 0 ? Outside : inside > 0 ? Inside : Circle;
    const float slack = std::max(inside, outside);
    branch.rangeLimit = rangeTravel_ + (slack > 0 ? slack : std::max(.5f, -slack));
}

void TreeFrustumCache::visit(const ForestTreeVisibility::Group& source, Patch& patch,
    std::size_t id, const Frustum& frustum, const HorizontalVisibilityRange* range,
    std::vector<std::size_t>& visible, ForestTreeVisibilityStats& stats) {
    auto& branch = patch.branches[id];
    const auto& index = source.index;
    const auto& node = index.nodes_[id];
    const bool radial = range && branch.rangeLimit <= rangeTravel_;
    const bool planes = branch.planeLimit <= planeTravel_;
    if (radial) {
        ++stats.testedNodes;
        classifyRange(node.bounds, branch);
    }
    if (range && branch.radial == Outside) return;
    if (planes) {
        if (!radial) ++stats.testedNodes;
        classifyPlanes(node.bounds, branch);
    }
    if (branch.plane == Outside) return;

    auto check = branch.plane;
    if (range && branch.radial == Circle) check = check == Inside ? Circle : All;
    const auto* ids = patch.ids.data() + node.first;
    if (check == Inside) {
        visible.insert(visible.end(), ids, ids + node.count);
        return;
    }
    if (node.left) {
        visit(source, patch, node.left, frustum, range, visible, stats);
        visit(source, patch, node.right, frustum, range, visible, stats);
        return;
    }
    const auto* order = index.order_.data() + node.first;
    stats.testedInstances += node.count;
    if (check == Circle) {
        for (std::size_t i = 0; i < node.count; ++i)
            if (range->intersects(index.bounds_[order[i]])) visible.push_back(ids[i]);
    } else if (check == All) {
        const auto first = visible.size();
        auto i = index.testPackets(frustum, range, order, node.count, nullptr, visible, stats);
        for (auto k = first; k < visible.size(); ++k) visible[k] = source.trees[visible[k]];
        for (; i < node.count; ++i) {
            const auto& box = index.bounds_[order[i]];
            if ((!range || range->intersects(box)) && frustum.intersects(box.minimum, box.maximum))
                visible.push_back(ids[i]);
        }
    } else {
        const auto n = glm::vec3(planes_[check]);
        const auto a = glm::abs(n);
        const auto w = planes_[check].w;
        stats.testedPlanes += node.count;
        for (std::size_t i = 0; i < node.count; ++i) {
            const auto& box = index.bounds_[order[i]];
            const auto center = (box.minimum + box.maximum) * .5f;
            const auto extent = (box.maximum - box.minimum) * .5f;
            if (glm::dot(n, center) + w + glm::dot(a, extent) >= -.01f) visible.push_back(ids[i]);
        }
    }
}

ForestTreeVisibilityStats TreeFrustumCache::query(const glm::mat4& projectionView, glm::vec3 eye,
    const std::vector<bool>& detailedPatches, std::vector<std::size_t>& visible,
    const HorizontalVisibilityRange* range) {
    visible.clear();
    ForestTreeVisibilityStats stats;
    if (forest_.groups_.empty()) return stats;
    if (detailedPatches.size() + 1 != forest_.groups_.size())
        throw std::runtime_error("Forest detail selection does not match visibility groups");
    const Frustum frustum(projectionView);
    advance(frustum, eye, range);
    patches_.resize(forest_.groups_.size());
    for (std::size_t i = 0; i < forest_.groups_.size(); ++i) {
        if (i && !detailedPatches[i - 1]) continue;
        const auto& group = forest_.groups_[i];
        if (!group.index.size() || (range && !range->intersects(group.bounds)) ||
            !frustum.intersects(group.bounds.minimum, group.bounds.maximum)) continue;
        if (i) ++stats.queriedPatches;
        auto& patch = patches_[i];
        if (patch.branches.empty()) {
            patch.branches.resize(group.index.nodes_.size());
            patch.ids.reserve(group.index.size());
            for (auto local : group.index.order_) patch.ids.push_back(group.trees[local]);
        }
        visit(group, patch, 0, frustum, range, visible, stats);
    }
    return stats;
}

} // namespace viewer
