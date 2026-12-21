#include "zombie_animation_buffer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <map>

namespace viewer {
namespace {
bool halfRepresentable(float value) {
    // Check before calling GLM: its overflow path deliberately raises a
    // floating-point overflow rather than silently saturating the value.
    return std::isfinite(value) && std::abs(value) <= 65504.0f;
}

bool fitsHalf(const AnimationVertex& frame) {
    for (int c = 0; c < 4; ++c)
        if (!halfRepresentable(frame.position[c]) || !halfRepresentable(frame.normal[c])) return false;
    return true;
}

glm::vec2 octahedralNormal(glm::vec3 n) {
    n /= std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    if (n.z >= 0) return {n.x, n.y};
    // Choose the positive edge for a zero component, including the south pole.
    return {(1 - std::abs(n.y)) * (n.x < 0 ? -1 : 1),
            (1 - std::abs(n.x)) * (n.y < 0 ? -1 : 1)};
}
}

std::optional<std::vector<PackedZombieAnimationPair>> packZombieAnimation(
    const std::vector<AnimationVertex>& frames) {
    std::vector<PackedZombieAnimationPair> packed((frames.size() + 1) / 2);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& frame = frames[i];
        if (!fitsHalf(frame)) return std::nullopt;
        const auto& p = frame.position;
        const auto& n = frame.normal;
        const auto x = glm::packHalf1x16(n.x), y = glm::packHalf1x16(n.y), z = glm::packHalf1x16(n.z);
        if ((n.x != 0 || n.y != 0 || n.z != 0) && ((x | y | z) & 0x7fffu) == 0) return std::nullopt;
        auto& pair = packed[i / 2];
        pair.positionAndNormalX[i % 2] = {glm::packHalf1x16(p.x), glm::packHalf1x16(p.y), glm::packHalf1x16(p.z), x};
        pair.normalYZ[2 * (i % 2)] = y;
        pair.normalYZ[2 * (i % 2) + 1] = z;
    }
    return packed;
}

std::vector<FloatZombieAnimationPair> floatZombieAnimation(const std::vector<AnimationVertex>& frames) {
    std::vector<FloatZombieAnimationPair> result((frames.size() + 1) / 2);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& p = frames[i].position;
        const auto& n = frames[i].normal;
        auto& pair = result[i / 2];
        pair.positionAndNormalX[i % 2] = {p.x, p.y, p.z, n.x};
        pair.normalYZ[2 * (i % 2)] = n.y;
        pair.normalYZ[2 * (i % 2) + 1] = n.z;
    }
    return result;
}

std::optional<IndexedZombieAnimation> indexZombieAnimation(
    const std::vector<AnimationVertex>& frames, std::size_t vertexCount) {
    if (!vertexCount || vertexCount > 65536 || frames.empty() || frames.size() % vertexCount)
        return std::nullopt;
    IndexedZombieAnimation result;
    std::vector<std::size_t> sources;
    // The first pose only suggests candidates. Vertices can coincide in idle
    // and move apart in a later clip. Check at most one candidate per vertex.
    std::map<std::array<float, 3>, std::uint16_t> first;
    for (std::size_t v = 0; v < vertexCount; ++v) {
        const auto& p = frames[v].position;
        if (!fitsHalf(frames[v])) return std::nullopt;
        const auto [it, inserted] = first.try_emplace({p.x, p.y, p.z}, std::uint16_t(sources.size()));
        auto index = it->second;
        if (!inserted) {
            const auto prior = sources[index];
            for (std::size_t f = 0; f < frames.size(); f += vertexCount) {
                if (std::memcmp(&frames[f + prior].position, &frames[f + v].position, 3 * sizeof(float))) {
                    index = std::uint16_t(sources.size());
                    break;
                }
            }
        }
        if (index == sources.size()) sources.push_back(v);
        result.positionIndices.push_back(index);
    }
    if (sources.size() == vertexCount) return std::nullopt;
    result.positionsPerFrame = sources.size();
    const auto stride = sources.size() + (vertexCount + 1) / 2;
    result.texels.reserve(frames.size() / vertexCount * stride);
    for (std::size_t f = 0; f < frames.size(); f += vertexCount) {
        for (const auto v : sources) {
            const auto& p = frames[f + v].position;
            if (!fitsHalf(frames[f + v])) return std::nullopt;
            result.texels.push_back({glm::packHalf1x16(p.x), glm::packHalf1x16(p.y), glm::packHalf1x16(p.z), 0});
        }
        for (std::size_t v = 0; v < vertexCount; ++v) {
            const auto& sample = frames[f + v];
            const auto n = glm::vec3(sample.normal);
            if (!fitsHalf(sample) || std::abs(glm::dot(n, n) - 1.f) > .001f) return std::nullopt;
            const auto oct = octahedralNormal(n);
            if (v % 2 == 0) result.texels.push_back({});
            result.texels.back()[2 * (v % 2)] = glm::packHalf1x16(oct.x);
            result.texels.back()[2 * (v % 2) + 1] = glm::packHalf1x16(oct.y);
        }
    }
    return result;
}

VisibilityBounds zombieAnimationHalfBounds(VisibilityBounds original) {
    auto result = original;
    for (int axis = 0; axis < 3; ++axis) {
        if (halfRepresentable(original.minimum[axis])) {
            const auto rounded = glm::unpackHalf1x16(glm::packHalf1x16(original.minimum[axis]));
            result.minimum[axis] = std::min(original.minimum[axis], rounded);
        }
        if (halfRepresentable(original.maximum[axis])) {
            const auto rounded = glm::unpackHalf1x16(glm::packHalf1x16(original.maximum[axis]));
            result.maximum[axis] = std::max(original.maximum[axis], rounded);
        }
    }
    return result;
}

} // namespace viewer
