#include "zombie_wound_skinning.hpp"

#include <algorithm>
#include <map>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <immintrin.h>
#define VIEWER_WOUND_SSE2 1
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#define VIEWER_WOUND_AVX 1
#endif
#endif

namespace viewer {

glm::vec3 posedWoundVertex(const AnimatedModel& asset, std::size_t p, std::size_t v,
                           const std::vector<glm::mat4>& palette) {
    const auto point = asset.model.primitives[p].vertices[v].position;
    if (p >= asset.animation.size() || asset.animation[p].skinning.empty()) return point;
    const auto& skin = asset.animation[p].skinning[v];
#ifdef VIEWER_WOUND_SSE2
    // Keep GLM's pairwise sums for a point with w=1. The unused fourth
    // coordinate stays in the register until the whole vertex is blended.
    const auto x = _mm_set1_ps(point.x), y = _mm_set1_ps(point.y), z = _mm_set1_ps(point.z);
    auto sum = _mm_setzero_ps();
    for (std::size_t i = 0; i < skin.weights.size(); ++i) {
        if (!(skin.weights[i] > 0)) continue;
        const auto& m = palette[skin.joints[i]];
        const auto xy = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(&m[0].x), x), _mm_mul_ps(_mm_loadu_ps(&m[1].x), y));
        const auto zt = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(&m[2].x), z), _mm_loadu_ps(&m[3].x));
        sum = _mm_add_ps(sum, _mm_mul_ps(_mm_add_ps(xy, zt), _mm_set1_ps(skin.weights[i])));
    }
    glm::vec4 result;
    _mm_storeu_ps(&result.x, sum);
#else
    glm::vec4 result(0);
    for (std::size_t i = 0; i < skin.weights.size(); ++i)
        if (skin.weights[i] > 0)
            result += palette[skin.joints[i]] * glm::vec4(point, 1) * skin.weights[i];
#endif
    return glm::vec3(result);
}

ZombieWoundSkin::ZombieWoundSkin(const AnimatedModel& asset, const ZombieWoundGeometry& geometry) {
#ifdef VIEWER_WOUND_AVX
    const bool batchVertices = __builtin_cpu_supports("avx");
#else
    constexpr bool batchVertices = false;
#endif
    // Preserve the order of positive influences, including repeated bones.
    // Sorting the bones would change the floating-point accumulation order.
    std::map<std::vector<std::uint32_t>, std::vector<Source>> groups;
    std::vector<std::uint32_t> bones;
    std::vector<std::vector<std::size_t>> index;
    for (std::size_t p = 0; p < geometry.regionVertices.size(); ++p) {
        const auto& selected = geometry.regionVertices[p];
        index.emplace_back(selected.size());
        for (std::size_t v = 0; v < selected.size(); ++v) {
            if (!selected[v]) continue;
            if (!batchVertices || p >= asset.animation.size() || asset.animation[p].skinning.empty()) {
                singles_.push_back({p, v});
                continue;
            }
            bones.clear();
            const auto& skin = asset.animation[p].skinning[v];
            for (std::size_t i = 0; i < skin.weights.size(); ++i)
                if (skin.weights[i] > 0) bones.push_back(skin.joints[i]);
            groups[bones].push_back({p, v});
        }
    }
    // Store only active weights. The prepared data lives for the asset's lifetime.
    std::size_t batchCount = 0, influenceCount = 0;
    for (const auto& [joints, vertices] : groups) {
        batchCount += vertices.size() / 8;
        influenceCount += (vertices.size() / 8) * joints.size();
    }
    batches_.reserve(batchCount);
    influences_.reserve(influenceCount);
    for (const auto& [joints, vertices] : groups) {
        std::size_t offset = 0;
        for (; offset + 8 <= vertices.size(); offset += 8) {
            auto& batch = batches_.emplace_back();
            batch.first = influences_.size();
            batch.count = joints.size();
            for (auto joint : joints) influences_.push_back({joint, {}});
            for (std::size_t lane = 0; lane < 8; ++lane) {
                const auto [p, v] = vertices[offset + lane];
                index[p][v] = (batches_.size() - 1) * 8 + lane;
                const auto& point = asset.model.primitives[p].vertices[v].position;
                batch.x[lane] = point.x;
                batch.y[lane] = point.y;
                batch.z[lane] = point.z;
                auto next = batch.first;
                for (float weight : asset.animation[p].skinning[v].weights)
                    if (weight > 0) influences_[next++].weights[lane] = weight;
            }
        }
        singles_.insert(singles_.end(), vertices.begin() + offset, vertices.end());
    }
    std::size_t next = 8 * batches_.size();
    for (const auto& vertex : singles_) index[vertex.primitive][vertex.vertex] = next++;

    // Preserve triangle order for melee and reuse the rim vertices for caps.
    const auto faces = std::count(geometry.regionTriangles.begin(), geometry.regionTriangles.end(), true);
    triangles.reserve(faces + geometry.closures.size());
    for (std::size_t p = 0; p < index.size(); ++p) {
        const auto& ids = asset.model.primitives[p].indices;
        for (std::size_t t = 0; t < ids.size(); t += 3) {
            const auto id = geometry.triangleOffsets[p] + t / 3;
            if (geometry.regionTriangles[id])
                triangles.push_back({id, {index[p][ids[t]], index[p][ids[t+1]], index[p][ids[t+2]]}});
        }
    }
    for (std::size_t t = 0; t < geometry.closures.size(); ++t) {
        Triangle face{geometry.triangleCount + t, {}};
        for (int i = 0; i < 3; ++i) {
            const auto& vertex = geometry.closures[t][i];
            face.points[i] = index[vertex.primitive][vertex.vertex];
        }
        triangles.push_back(face);
    }
}

#ifdef VIEWER_WOUND_AVX
__attribute__((target("avx")))
void ZombieWoundSkin::poseBatches(const std::vector<glm::mat4>& palette, glm::vec3* output) const {
    for (const auto& batch : batches_) {
        const auto x = _mm256_loadu_ps(batch.x.data());
        const auto y = _mm256_loadu_ps(batch.y.data());
        const auto z = _mm256_loadu_ps(batch.z.data());
        __m256 sum[3]{};
        for (std::size_t i = 0; i < batch.count; ++i) {
            const auto& influence = influences_[batch.first + i];
            const auto& m = palette[influence.bone];
            const auto weight = _mm256_loadu_ps(influence.weights.data());
            for (int r = 0; r < 3; ++r) {
                const auto xy = _mm256_add_ps(_mm256_mul_ps(x, _mm256_set1_ps(m[0][r])),
                                              _mm256_mul_ps(y, _mm256_set1_ps(m[1][r])));
                const auto zt = _mm256_add_ps(_mm256_mul_ps(z, _mm256_set1_ps(m[2][r])), _mm256_set1_ps(m[3][r]));
                sum[r] = _mm256_add_ps(sum[r], _mm256_mul_ps(_mm256_add_ps(xy, zt), weight));
            }
        }
        Lanes result[3];
        for (int r = 0; r < 3; ++r) _mm256_storeu_ps(result[r].data(), sum[r]);
        for (int i = 0; i < 8; ++i) *output++ = {result[0][i], result[1][i], result[2][i]};
    }
}
#endif

std::vector<glm::vec3> ZombieWoundSkin::pose(const AnimatedModel& asset, const std::vector<glm::mat4>& palette) const {
    std::vector<glm::vec3> result(batches_.size() * 8 + singles_.size());
#ifdef VIEWER_WOUND_AVX
    // Only the AVX-capable preparation path can produce full batches.
    if (!batches_.empty()) poseBatches(palette, result.data());
#endif
    auto next = batches_.size() * 8;
    for (const auto& vertex : singles_)
        result[next++] = posedWoundVertex(asset, vertex.primitive, vertex.vertex, palette);
    return result;
}

} // namespace viewer
