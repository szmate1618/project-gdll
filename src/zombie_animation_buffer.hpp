#pragma once

#include "animated_model.hpp"
#include "visibility.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace viewer {

// Three RGBA texels for two consecutive samples, even across a frame boundary.
// Each position fits in one fetch for shadows. The last texel shares the two
// remaining normal components of each sample. Only the final pair may be short.
template<typename T>
struct ZombieAnimationPair {
    std::array<std::array<T, 4>, 2> positionAndNormalX{};
    std::array<T, 4> normalYZ{};
};
using PackedZombieAnimationPair = ZombieAnimationPair<std::uint16_t>;
using FloatZombieAnimationPair = ZombieAnimationPair<float>;
static_assert(sizeof(PackedZombieAnimationPair) == 24);
static_assert(sizeof(FloatZombieAnimationPair) == 48);

// Transient GPU-upload storage; canonical CPU animation samples are unchanged.
// nullopt retains FP32 for a nonfinite/out-of-range component or a nonzero
// normal whose xyz components would all round to zero. No values are clipped.
std::optional<std::vector<PackedZombieAnimationPair>> packZombieAnimation(
    const std::vector<AnimationVertex>& frames);
std::vector<FloatZombieAnimationPair> floatZombieAnimation(
    const std::vector<AnimationVertex>& frames);

// Hard edges and UV seams often split a position into several render vertices.
// Share only trajectories that agree for the entire animation. Each frame has
// one RGBA16F texel per distinct position, followed by two octahedral normals
// per texel in original vertex order. The remap is constant across all clips.
struct IndexedZombieAnimation {
    std::vector<std::uint16_t> positionIndices;
    std::size_t positionsPerFrame = 0;
    std::vector<std::array<std::uint16_t, 4>> texels;
};

// Use the paired layout for unshared positions, non-unit normals and rigs
// outside the 16-bit index range.
std::optional<IndexedZombieAnimation> indexZombieAnimation(
    const std::vector<AnimationVertex>& frames, std::size_t vertexCount);

// Enclose both original and decoded-half positions using only six endpoint
// conversions. Half rounding is monotonic, so rounded extrema also enclose
// every decoded sample and linear interpolation between samples. Endpoints
// outside finite half range stay unchanged; their geometry uses FP32 fallback.
VisibilityBounds zombieAnimationHalfBounds(VisibilityBounds original);

} // namespace viewer
