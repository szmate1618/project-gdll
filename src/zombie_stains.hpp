#pragma once

#include "animated_model.hpp"
#include <algorithm>

namespace viewer {

// Torso, head, left/right arms and left/right legs. Resolve descendants such
// as hands through the same rig mapping for hit events and vertex uploads.
inline unsigned zombieStainRegion(const AnimatedModel& asset, int bone) {
    for (std::size_t depth = 0; depth < asset.skeleton.size() && bone >= 0 &&
         std::size_t(bone) < asset.skeleton.size(); ++depth) {
        for (std::size_t part = 0; part < ragdollPartCount; ++part) {
            if (asset.ragdollBones[part] != bone) continue;
            if (part < std::size_t(RagdollPart::head)) return 0;
            if (part == std::size_t(RagdollPart::head)) return 1;
            return 2 + unsigned(part - std::size_t(RagdollPart::upperArmLeft)) / 2;
        }
        bone = asset.skeleton[bone].parent;
    }
    return 0;
}

inline void addZombieStain(std::uint32_t& stains, unsigned region, unsigned amount) {
    const auto shift = 4 * region;
    const auto existing = (stains >> shift) & 15u;
    stains += std::min(amount, 15u - existing) << shift;
}
} // namespace viewer
