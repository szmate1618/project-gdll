#include "tree_canopy.hpp"
#include "visibility.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
float canopyRadius(const TreeInstance& tree) {
    // Equal-area circular proxy for the visible crown footprint. Limit very
    // large crowns to a local 60 m influence rather than shading an entire map.
    return std::min(20.0f, 0.5f * std::sqrt(tree.dimensions.x) * std::sqrt(tree.dimensions.z));
}

float cover(const TreeInstance& neighbor, float radius, glm::vec3 sample) {
    const auto delta = glm::vec2(neighbor.transform[3].x - sample.x,
                                neighbor.transform[3].z - sample.z);
    const float distance = glm::length(delta);
    const float above = neighbor.transform[3].y + neighbor.dimensions.y - sample.y;
    // Broad, soft coverage approximates obstructed sky, including oblique rays.
    // Crowns below the sample cannot darken it. No billboard normal is used.
    const float edge = 1.0f - glm::smoothstep(radius, 3.0f * radius, distance);
    const float overhead = glm::smoothstep(0.0f, 0.35f * neighbor.dimensions.y, above);
    // Barely overtopping crowns obstruct little sky at the exposed tree top.
    return edge * overhead * overhead * radius * radius / (radius * radius + glm::dot(delta, delta));
}

float light(double coverage) {
    // Retain detail even in dense interiors; exposed/isolated trees stay at 1.
    return static_cast<float>(0.30 + 0.70 * std::exp(-1.5 * coverage));
}
} // namespace

std::vector<TreeCanopyShade> estimateTreeCanopyShade(const std::vector<TreeInstance>& trees) {
    std::vector<VisibilityBounds> influence;
    std::vector<float> radii;
    influence.reserve(trees.size());
    radii.reserve(trees.size());
    for (const auto& tree : trees) {
        const float radius = canopyRadius(tree);
        radii.push_back(radius);
        const glm::vec3 center(tree.transform[3].x, 0, tree.transform[3].z);
        const glm::vec3 extent(3.0f * radius, 0, 3.0f * radius);
        influence.push_back({center - extent, center + extent});
    }
    const VisibilityIndex index(influence);
    std::vector<std::size_t> neighbors;
    std::vector<TreeCanopyShade> result;
    result.reserve(trees.size());
    for (std::size_t i = 0; i < trees.size(); ++i) {
        const auto& tree = trees[i];
        const glm::vec3 feet(tree.transform[3]);
        const glm::vec3 point(feet.x, 0, feet.z);
        index.query(VisibilityBounds{point, point}, neighbors);
        double lowerCover = 0, upperCover = 0;
        for (const auto neighbor : neighbors) {
            if (neighbor == i) continue;
            lowerCover += cover(trees[neighbor], radii[neighbor], feet + glm::vec3(0, 0.20f * tree.dimensions.y, 0));
            upperCover += cover(trees[neighbor], radii[neighbor], feet + glm::vec3(0, 0.95f * tree.dimensions.y, 0));
        }
        result.push_back({feet.y, 1.0f / tree.dimensions.y, light(lowerCover), light(upperCover)});
    }
    return result;
}

CanopyMap buildCanopyMap(const std::vector<TreeInstance>& trees, int maxSide) {
    CanopyMap result;
    glm::vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
    for (const auto& tree : trees) {
        if (!tree.collidable) continue; // Low shrubs do not form an overhead canopy.
        const auto top = glm::vec3(tree.transform[3]) + glm::vec3(0, tree.dimensions.y, 0);
        const float reach = 2.f * canopyRadius(tree);
        lo = glm::min(lo, top - glm::vec3(reach, 0, reach));
        hi = glm::max(hi, top + glm::vec3(reach, 0, reach));
    }
    if (lo.x > hi.x || maxSide < 4) return result;

    // Two metres per sample on ordinary maps. Bound memory on large levels
    // and leave a clear texel on all sides for clamped lookups outside the map.
    const glm::vec2 span(hi.x - lo.x, hi.z - lo.z);
    const int limit = std::min(maxSide, 4096);
    const float step = std::max(2.f, std::max(span.x, span.y) / float(limit - 2));
    result.size = glm::min(glm::ivec2(glm::ceil(span / step)) + 2, glm::ivec2(limit));
    result.origin = glm::vec2(lo.x, lo.z) - step;
    result.scale = 1.f / (glm::vec2(result.size) * step);
    result.height = {lo.y, std::max(hi.y - lo.y, 1.f)};
    result.texels.resize(result.size.x * result.size.y, glm::u8vec2(0));

    // Stamp only the soft footprint of each crown. Saturating addition keeps
    // overlapping crowns independent of instance order. A lone tree obstructs
    // about a third of the hemisphere even directly below its centre.
    for (const auto& tree : trees) {
        if (!tree.collidable) continue;
        const auto root = tree.transform[3];
        const auto center = (glm::vec2(root.x, root.z) - result.origin) / step - .5f;
        const float radius = std::max(1.f, 2.f * canopyRadius(tree) / step);
        const auto begin = glm::max(glm::ivec2(1), glm::ivec2(glm::ceil(center - radius)));
        const auto end = glm::min(result.size - 2, glm::ivec2(glm::floor(center + radius)));
        const float top = (root.y + tree.dimensions.y - lo.y) / result.height.y;
        const auto height = static_cast<unsigned char>(glm::clamp(top, 0.f, 1.f) * 255.f + .5f);
        for (int z = begin.y; z <= end.y; ++z) {
            for (int x = begin.x; x <= end.x; ++x) {
                const auto d = (glm::vec2(x, z) - center) / radius;
                const float weight = 1.f - glm::dot(d, d);
                if (weight <= 0.f) continue;
                const int amount = int(90.f * weight * weight + .5f);
                if (!amount) continue;
                auto& texel = result.texels[z * result.size.x + x];
                texel.r = static_cast<unsigned char>(std::min(255, texel.r + amount));
                texel.g = std::max(texel.g, height);
            }
        }
    }
    return result;
}
} // namespace viewer
