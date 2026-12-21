#include "forest_tree_visibility.hpp"

#include <stdexcept>

namespace viewer {

ForestTreeVisibilityStats TreeFrustumCache::query(const glm::mat4& projectionView, glm::vec3 eye,
    const std::vector<bool>& detailedPatches, std::vector<std::size_t>& visible,
    const HorizontalVisibilityRange* range) {
    visible.clear();
    ForestTreeVisibilityStats stats;
    if (forest_.groups_.empty()) return stats;
    if (detailedPatches.size() + 1 != forest_.groups_.size())
        throw std::runtime_error("Forest detail selection does not match visibility groups");
    const Frustum frustum(projectionView);
    cache_.begin(frustum, eye, range, forest_.groups_.size());
    for (std::size_t i = 0; i < forest_.groups_.size(); ++i) {
        if (i && !detailedPatches[i - 1]) continue;
        const auto& group = forest_.groups_[i];
        if (!group.index.size() || (range && !range->intersects(group.bounds)) ||
            !frustum.intersects(group.bounds.minimum, group.bounds.maximum)) continue;
        if (i) ++stats.queriedPatches;
        cache_.append(i, group.index, &group.trees, frustum, range, visible, stats);
    }
    return stats;
}

} // namespace viewer
