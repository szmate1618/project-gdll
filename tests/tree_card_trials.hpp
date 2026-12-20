#pragma once

#include "tree_card_split.hpp"
#include <algorithm>
#include <cmath>
#include <ostream>

namespace viewer::trial {
struct CardTrial {
    TreeCardShape shape;
    const char* name;
    bool gpu;
    bool shrubs = false;
};

// Three shapes, optionally crossed with CPU and GPU selection. Use all
// permutations for three trials and balance predecessors for six. On round
// zero the split is first and each GPU trial follows its CPU reference.
inline CardTrial cardTrial(bool gpu, bool shrubs, int round, int variant) {
    using S = TreeCardShape;
    if (shrubs) {
        constexpr CardTrial trials[]{
            {S::Split,"split",false}, {S::Split,"shrubs",false,true},
            {S::Outline,"outline",false}, {S::Outline,"both",false,true}
        };
        constexpr int sequence[]{0,1,3,2};
        return trials[(round+sequence[variant])%4];
    }
    constexpr CardTrial trials[]{
        {S::Split,"split",false}, {S::Rectangle,"rectangle",false}, {S::Outline,"outline",false},
        {S::Split,"gpu-split",true}, {S::Rectangle,"gpu-rectangle",true}, {S::Outline,"gpu-outline",true}
    };
    if (!gpu) return trials[(round + (round%6 < 3 ? variant : 3-variant))%3];
    constexpr int order[]{0,1,5,2,4,3};
    constexpr int inverse[]{0,1,3,5,4,2};
    return trials[inverse[(order[variant]+round)%6]];
}

// Retriangulation changes interpolation rounding, even for an affine card.
// Separate exact differences from clearly visible changes at leaf edges.
template<class Capture>
void cardDifferences(std::ostream& out, const Capture& reference, const Capture& sample) {
    std::size_t changed = 0, strong = 0, depth = 0;
    std::uint64_t total = 0;
    for (std::size_t i=0; i<sample.depth.size(); ++i) {
        int peak = 0;
        for (int c=0; c<3; ++c) {
            const int d = std::abs(int(sample.rgb[3*i+c])-reference.rgb[3*i+c]);
            total += d;
            peak = std::max(peak,d);
        }
        changed += peak != 0;
        strong += peak >= 16;
        depth += sample.depth[i] != reference.depth[i];
    }
    out << ',' << changed << ',' << strong << ',' << double(total)/sample.rgb.size() << ',' << depth << '\n';
}
} // namespace viewer::trial
