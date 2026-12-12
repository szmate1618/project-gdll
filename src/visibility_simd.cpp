#include "visibility.hpp"
#include <cmath>
#include <limits>

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#include <immintrin.h>
#define VIEWER_VISIBILITY_AVX2 1
#endif

namespace viewer {
#ifdef VIEWER_VISIBILITY_AVX2
namespace {
// Keep the target local. Even the dispatch function must run on older CPUs.
// The gathers use byte offsets into the original, mutable array of bounds.
__attribute__((target("avx2,popcnt")))
std::size_t testEight(const VisibilityBounds* boxes, const std::size_t* ids, std::size_t count,
                      const std::array<glm::vec4, 6>& planes, const HorizontalVisibilityRange* range,
                      std::uint8_t* hints, std::vector<std::size_t>& visible, VisibilityStats& stats) {
    const auto half = _mm256_set1_ps(.5f);
    std::size_t first = 0;
    for (; first + 8 <= count; first += 8) {
        const auto* id = ids + first;
        const auto indices = _mm256_setr_epi32(id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7]);
        const auto offsets = _mm256_mullo_epi32(indices, _mm256_set1_epi32(sizeof(VisibilityBounds)));
        const auto minX = _mm256_i32gather_ps(&boxes->minimum.x, offsets, 1);
        const auto minZ = _mm256_i32gather_ps(&boxes->minimum.z, offsets, 1);
        const auto maxX = _mm256_i32gather_ps(&boxes->maximum.x, offsets, 1);
        const auto maxZ = _mm256_i32gather_ps(&boxes->maximum.z, offsets, 1);
        unsigned active = 255;
        if (range) {
            const auto x = _mm256_set1_ps(range->center.x), z = _mm256_set1_ps(range->center.y);
            const auto dx = _mm256_min_ps(_mm256_max_ps(x, minX), maxX) - x;
            const auto dz = _mm256_min_ps(_mm256_max_ps(z, minZ), maxZ) - z;
            const auto radius2 = _mm256_set1_ps(range->radius * range->radius);
            active = _mm256_movemask_ps(_mm256_cmp_ps(dx * dx + dz * dz, radius2, _CMP_LE_OQ));
            if (!active) continue;
        }
        const auto minY = _mm256_i32gather_ps(&boxes->minimum.y, offsets, 1);
        const auto maxY = _mm256_i32gather_ps(&boxes->maximum.y, offsets, 1);
        const auto cx = (minX + maxX) * half, cy = (minY + maxY) * half, cz = (minZ + maxZ) * half;
        const auto hx = (maxX - minX) * half, hy = (maxY - minY) * half, hz = (maxZ - minZ) * half;
        // Nearby objects often share a rejecting plane. Use one hint per
        // packet and keep every plane available for the surviving lanes.
        const unsigned preferred = hints ? hints[id[7]] : 0;
        for (unsigned test = 0; active && test < planes.size(); ++test) {
            const auto k = test == 0 ? preferred : (test == preferred ? 0 : test);
            const auto& p = planes[k];
            const auto distance = (_mm256_set1_ps(p.x) * cx + _mm256_set1_ps(p.y) * cy)
                                + _mm256_set1_ps(p.z) * cz + _mm256_set1_ps(p.w);
            const auto radius = (_mm256_set1_ps(std::abs(p.x)) * hx + _mm256_set1_ps(std::abs(p.y)) * hy)
                              + _mm256_set1_ps(std::abs(p.z)) * hz;
            unsigned rejected = active & _mm256_movemask_ps(
                _mm256_cmp_ps(distance + radius, _mm256_set1_ps(-.01f), _CMP_LT_OQ));
            stats.testedPlanes += __builtin_popcount(active);
            active ^= rejected;
            if (hints && rejected) {
                if (!test) stats.temporalRejects += __builtin_popcount(rejected);
                for (; rejected; rejected &= rejected - 1) hints[id[__builtin_ctz(rejected)]] = k;
            }
        }
        if (active == 255) visible.insert(visible.end(), id, id + 8);
        else for (; active; active &= active - 1) visible.push_back(id[__builtin_ctz(active)]);
    }
    return first;
}
} // namespace
#endif

std::size_t VisibilityIndex::testPackets(const Frustum& frustum, const HorizontalVisibilityRange* range,
                                         const std::size_t* ids, std::size_t count, std::uint8_t* hints,
                                         std::vector<std::size_t>& visible, VisibilityStats& stats) const {
#ifdef VIEWER_VISIBILITY_AVX2
    static const bool supported = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("popcnt");
    if (supported && size() <= std::numeric_limits<int>::max() / sizeof(VisibilityBounds))
        return testEight(bounds_.data(), ids, count, frustum.planes_, range, hints, visible, stats);
#else
    (void)frustum; (void)range; (void)ids; (void)count; (void)hints; (void)visible; (void)stats;
#endif
    return 0;
}
} // namespace viewer
