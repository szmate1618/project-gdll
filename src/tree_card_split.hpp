#pragma once
#include "model.hpp"
#include <optional>

namespace viewer {
// CPU-only preparation of upright healthy-tree cards. Original vertices and
// indices stay first, followed by two replacement quads in the same primitive.
// UVs remain in the original image; no texture or instance bounds are changed.
struct TreeCardSplit {
    Primitive mesh;
    float canopyV = 0;
    glm::vec2 trunkU{0, 1};
    float areaRatio = 1;
};
// Requires an upright rectangular card with an affine, full-image UV mapping.
// The caller restricts this to healthy tree assets, excluding shrubs/bare trees.
std::optional<TreeCardSplit> splitTreeCard(const Model& model, const Primitive& card);

enum class TreeCardShape { Original, Split, Rectangle, Outline };
inline constexpr TreeCardShape defaultTreeCardShape = TreeCardShape::Outline;

struct TreeCardRange {
    std::uint32_t first = 0, count = 0; // Index units, not bytes.
};
struct TreeCardRanges {
    TreeCardRange original, split, rectangle, outline;
    glm::vec2 canopyY{}; // Original upright canopy's lower and upper local Y for wind.
    TreeCardRange select(TreeCardShape shape, bool billboard) const {
        if (shape == TreeCardShape::Original) return original;
        if (billboard || shape == TreeCardShape::Split) return split;
        return shape == TreeCardShape::Rectangle ? rectangle : outline;
    }
};

// Append full-detail alternatives to one healthy tree primitive. The trunk
// and distant cards stay identical to the existing split. Each range still
// fits in one instanced draw, including the trunk when present.
TreeCardRanges prepareTreeCard(const Model& model, Primitive& card, bool pine);
// The three atlas quads from forestShrubModel share a single primitive.
TreeCardRanges prepareShrubCards(const Model& model, Primitive& mesh);
} // namespace viewer
