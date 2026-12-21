#include "frustum_cache.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
// One unit of plane travel covers either a unit change of normal or this
// many metres of translation. The choice affects reuse, never visibility.
constexpr float scale = 40.f;
constexpr int farPlane = 5;
}

bool FrustumMotion::advance(const Frustum& frustum, glm::vec3 eye) {
    const auto& far = frustum.planes_[farPlane];
    const auto distance = [&](glm::vec3 p) { return glm::dot(glm::vec3(far), p) + far.w; };
    bool coherent = true;
    if (!epoch_ || glm::distance(eye, anchor_) > scale ||
        (farRadius_ > 0 && distance(anchor_) < farRadius_)) {
        coherent = !epoch_;
        anchor_ = eye;
        // The extracted far plane can jitter as nearly equal matrix rows
        // cancel. Certify the ball around the anchor that it cannot clip.
        // Branches beyond that ball use a second travel coordinate which
        // includes far-plane movement, so we can reject whole distant branches.
        farRadius_ = distance(eye) > scale ? distance(eye) * .5f : 0.f;
        ++epoch_;
        travel_ = fullTravel_ = 0;
    } else {
        const auto change = [&](int i) {
            const auto delta = glm::dvec4(frustum.planes_[i]) - glm::dvec4(planes_[i]);
            const auto n = glm::dvec3(delta);
            const double offset = glm::dot(n, glm::dvec3(anchor_)) + delta.w;
            return std::max(glm::length(n), std::abs(offset) / scale);
        };
        double step = 0;
        for (int i = 0; i < farPlane; ++i) step = std::max(step, change(i));
        travel_ += step;
        fullTravel_ += std::max(step, change(farPlane));
        coherent = step < .25;
    }
    planes_ = frustum.planes_;
    return coherent;
}

void FrustumMotion::classify(const VisibilityBounds& box, Rule& rule) const {
    rule.epoch = epoch_;
    const auto center = (box.minimum + box.maximum) * .5f;
    const auto extent = (box.maximum - box.minimum) * .5f;
    const float reach = glm::length(glm::abs(center - anchor_) + extent);
    // For any point p in this branch, a plane's signed distance changes
    // by at most step * (scale + |p - anchor|). Keep the 1 cm frustum
    // tolerance and floating-point roundoff inside the uncertain band.
    const float inverse = 1.f / (scale + reach);
    const float guard = .02f + 1.e-5f * (glm::length(glm::abs(center) + extent) + glm::length(anchor_));
    rule.includeFar = reach + guard >= farRadius_;
    const double current = travel(rule);
    constexpr float unbounded = std::numeric_limits<float>::infinity();
    float outside = -unbounded, inside = unbounded, second = unbounded;
    std::uint8_t nearest = 0;
    const auto count = rule.includeFar ? 6 : farPlane;
    for (std::uint8_t i = 0; i < count; ++i) {
        const auto n = glm::vec3(planes_[i]);
        const float h = glm::dot(n, center) + planes_[i].w;
        const float radius = glm::dot(glm::abs(n), extent);
        const float slack = (h - radius - guard) * inverse;
        outside = std::max(outside, (-h - radius - guard) * inverse);
        if (slack < inside) {
            second = inside;
            inside = slack;
            nearest = i;
        } else second = std::min(second, slack);
    }
    if (outside > 0) {
        rule.check = Outside;
        rule.limit = current + outside;
    } else if (inside > 0) {
        rule.check = Inside;
        rule.limit = current + inside;
    } else {
        // A mixed branch always descends or tests its members. Delay trying
        // to collapse it again, but never skip a second plane past its limit.
        const float retry = std::max(.06f, std::min(-inside, -outside));
        rule.check = second > 0 ? nearest : std::uint8_t(All);
        rule.limit = current + (second > 0 ? std::min(second, retry) : retry);
    }
}

Frustum::Relation FrustumMotion::testPlane(const VisibilityBounds& box, std::uint8_t plane) const {
    const auto n = glm::vec3(planes_[plane]);
    const auto center = (box.minimum + box.maximum) * .5f;
    const auto extent = (box.maximum - box.minimum) * .5f;
    const float h = glm::dot(n, center) + planes_[plane].w;
    const float radius = glm::dot(glm::abs(n), extent);
    if (h + radius < -.01f) return Frustum::Relation::Outside;
    return h - radius < .01f ? Frustum::Relation::Intersecting : Frustum::Relation::Inside;
}

bool FrustumCache::begin(const Frustum& frustum, glm::vec3 eye, const HorizontalVisibilityRange* range,
                         std::size_t count) {
    const bool coherent = motion_.advance(frustum, eye);
    // A full capture omits the range. Resume at the last bounded
    // query's center and radius when we return to the foreground.
    if (range) {
        rangeTravel_ += glm::distance(glm::dvec2(range->center), glm::dvec2(range_.center)) +
                        std::abs(double(range->radius) - range_.radius);
        range_ = *range;
    }
    states_.resize(count);
    return coherent;
}

void FrustumCache::classifyRange(const VisibilityBounds& box, Branch& branch) const {
    const glm::vec2 lo{box.minimum.x, box.minimum.z}, hi{box.maximum.x, box.maximum.z};
    const auto nearest = glm::clamp(range_.center, lo, hi);
    const auto farthest = glm::max(glm::abs(lo - range_.center), glm::abs(hi - range_.center));
    const float outside = glm::distance(nearest, range_.center) - range_.radius - .05f;
    const float inside = range_.radius - glm::length(farthest) - .05f;
    using Relation = Frustum::Relation;
    branch.radial = outside > 0 ? Relation::Outside : inside > 0 ? Relation::Inside : Relation::Intersecting;
    const float slack = std::max(inside, outside);
    branch.rangeLimit = rangeTravel_ + (slack > 0 ? slack : std::max(.5f, -slack));
}

void FrustumCache::visit(const VisibilityIndex& index, State& state, std::size_t id,
    const std::vector<std::size_t>* mapping, const Frustum& frustum, const HorizontalVisibilityRange* range,
    std::vector<std::size_t>& visible, VisibilityStats& stats) {
    using Relation = Frustum::Relation;
    auto& branch = state.branches[id];
    const auto& node = index.nodes_[id];
    const bool radial = range && branch.rangeLimit <= rangeTravel_;
    if (radial) {
        ++stats.testedNodes;
        classifyRange(node.bounds, branch);
    }
    if (range && branch.radial == Relation::Outside) return;
    if (motion_.expired(branch.plane)) {
        if (!radial) ++stats.testedNodes;
        motion_.classify(node.bounds, branch.plane);
    }
    const auto check = branch.plane.check;
    if (check == FrustumMotion::Outside) return;

    const auto* order = index.order_.data() + node.first;
    const auto* ids = mapping ? state.ids.data() + node.first : order;
    const bool clipRange = range && branch.radial == Relation::Intersecting;
    if (check == FrustumMotion::Inside && !clipRange) {
        visible.insert(visible.end(), ids, ids + node.count);
        return;
    }
    if (node.left) {
        visit(index, state, node.left, mapping, frustum, range, visible, stats);
        visit(index, state, node.right, mapping, frustum, range, visible, stats);
        return;
    }
    stats.testedInstances += node.count;
    if (check == FrustumMotion::Inside) {
        for (std::size_t i = 0; i < node.count; ++i)
            if (range->intersects(index.bounds_[order[i]])) visible.push_back(ids[i]);
    } else if (check == FrustumMotion::All || clipRange) {
        const auto first = visible.size();
        auto i = index.testPackets(frustum, range, order, node.count, nullptr, visible, stats);
        if (mapping)
            for (auto k = first; k < visible.size(); ++k) visible[k] = (*mapping)[visible[k]];
        for (; i < node.count; ++i) {
            const auto& box = index.bounds_[order[i]];
            if ((!range || range->intersects(box)) && frustum.intersects(box.minimum, box.maximum))
                visible.push_back(ids[i]);
        }
    } else {
        stats.testedPlanes += node.count;
        for (std::size_t i = 0; i < node.count; ++i)
            if (motion_.testPlane(index.bounds_[order[i]], check) != Relation::Outside)
                visible.push_back(ids[i]);
    }
}

void FrustumCache::append(std::size_t slot, const VisibilityIndex& index,
    const std::vector<std::size_t>* mapping, const Frustum& frustum, const HorizontalVisibilityRange* range,
    std::vector<std::size_t>& visible, VisibilityStats& stats) {
    if (!index.size()) return;
    auto& state = states_[slot];
    if (state.revision != index.revision()) {
        state.branches.assign(index.nodes_.size(), {});
        state.ids.clear();
        if (mapping) {
            state.ids.reserve(index.size());
            for (auto local : index.order_) state.ids.push_back((*mapping)[local]);
        }
        state.revision = index.revision();
    }
    visit(index, state, 0, mapping, frustum, range, visible, stats);
}

VisibilityStats FrustumCache::query(const VisibilityIndex& index, const glm::mat4& projectionView,
    glm::vec3 eye, std::vector<std::size_t>& visible, const HorizontalVisibilityRange* range) {
    visible.clear();
    const Frustum frustum(projectionView);
    // On a cut the ordinary traversal costs less than rebuilding every
    // branch rule for a view that may immediately change again.
    if (!begin(frustum, eye, range, 1)) return index.query(projectionView, visible, range);
    VisibilityStats stats;
    append(0, index, nullptr, frustum, range, visible, stats);
    return stats;
}

} // namespace viewer
