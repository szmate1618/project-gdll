#include "tree_depth_order.hpp"

#include <array>
#include <cstring>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define VIEWER_TREE_SSE2 1
#include <emmintrin.h>
#endif

namespace viewer {
namespace {
constexpr std::size_t bandCount = 128;
constexpr float bandWidth = 8;
}

TreeDepthOrder::TreeDepthOrder(const std::vector<VisibilityBounds>& bounds) {
    centers_.reserve(bounds.size());
    for (const auto& box : bounds)
        centers_.emplace_back(box.minimum * .5f + box.maximum * .5f, 0.f);
}

void TreeDepthOrder::sort(std::vector<std::size_t>& instances, glm::vec3 eye, glm::vec3 forward) {
    if (instances.size() < 2) return;
    std::array<std::size_t, bandCount> offsets{};
    bands_.resize(instances.size());
    std::size_t i = 0;
#ifdef VIEWER_TREE_SSE2
    // Gather four centers in query order. Keep the scalar dot product's
    // (X + Y) + Z rounding at band boundaries, then truncate positive depths.
    for (; i + 4 <= instances.size(); i += 4) {
        auto x = _mm_loadu_ps(&centers_.at(instances[i]).x);
        auto y = _mm_loadu_ps(&centers_.at(instances[i+1]).x);
        auto z = _mm_loadu_ps(&centers_.at(instances[i+2]).x);
        auto w = _mm_loadu_ps(&centers_.at(instances[i+3]).x);
        _MM_TRANSPOSE4_PS(x, y, z, w);
        const auto dx = _mm_mul_ps(_mm_sub_ps(x, _mm_set1_ps(eye.x)), _mm_set1_ps(forward.x));
        const auto dy = _mm_mul_ps(_mm_sub_ps(y, _mm_set1_ps(eye.y)), _mm_set1_ps(forward.y));
        const auto dz = _mm_mul_ps(_mm_sub_ps(z, _mm_set1_ps(eye.z)), _mm_set1_ps(forward.z));
        const auto depth = _mm_add_ps(_mm_add_ps(dx, dy), dz);
        const auto scaled = _mm_mul_ps(depth, _mm_set1_ps(1.f / bandWidth));
        const auto clamped = _mm_min_ps(_mm_max_ps(scaled, _mm_setzero_ps()), _mm_set1_ps(bandCount - 1));
        const auto indices = _mm_cvttps_epi32(clamped);
        const auto pairs = _mm_packs_epi32(indices, indices);
        const auto bytes = _mm_cvtsi128_si32(_mm_packus_epi16(pairs, pairs));
        std::memcpy(&bands_[i], &bytes, sizeof(bytes));
        for (std::size_t lane = 0; lane < 4; ++lane) ++offsets[bands_[i+lane]];
    }
#endif
    for (; i < instances.size(); ++i) {
        const float depth = glm::dot(glm::vec3(centers_.at(instances[i])) - eye, forward);
        const auto band = !(depth > 0) ? std::size_t{0}
            : depth >= bandWidth*(bandCount-1) ? bandCount-1
            : static_cast<std::size_t>(depth/bandWidth);
        bands_[i] = static_cast<std::uint8_t>(band);
        ++offsets[band];
    }
    // No scatter/copy is needed if all candidates are in the same band.
    if (offsets[bands_.front()] == instances.size()) return;
    std::size_t first = 0;
    for (auto& offset : offsets) {
        const auto count = offset;
        offset = first;
        first += count;
    }
    scratch_.resize(instances.size());
    for (std::size_t i = 0; i < instances.size(); ++i)
        scratch_[offsets[bands_[i]]++] = instances[i];
    instances.swap(scratch_);
}

} // namespace viewer
