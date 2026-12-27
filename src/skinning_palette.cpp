#include "skinning_palette.hpp"
#include "affine_transform.hpp"

#include <cstring>
#include <stdexcept>

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#include <immintrin.h>
#define VIEWER_PALETTE_AVX 1
#endif

namespace viewer {
#ifdef VIEWER_PALETTE_AVX
namespace {
// Compute two output columns per register. Keep AVX inside this function
// so the dispatcher and the rest of the executable run on older CPUs.
__attribute__((target("avx")))
void applyInverseBindsAvx(const std::vector<SkeletonBone>& skeleton, const glm::mat4* pose, glm::mat4* output) {
    static_assert(sizeof(glm::mat4) == 2 * sizeof(__m256));
    for (std::size_t i = 0; i < skeleton.size(); ++i) {
        const auto& bind = skeleton[i].inverseBind;
        const auto x = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(&pose[i][0]));
        const auto y = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(&pose[i][1]));
        const auto z = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(&pose[i][2]));
        const auto t = _mm256_broadcast_ps(reinterpret_cast<const __m128*>(&pose[i][3]));
        for (int j = 0; j < 4; j += 2) {
            __m256 pair;
            std::memcpy(&pair, &bind[j], sizeof pair);
            const auto first = _mm256_mul_ps(x, _mm256_permute_ps(pair, _MM_SHUFFLE(0,0,0,0)));
            const auto second = _mm256_mul_ps(y, _mm256_permute_ps(pair, _MM_SHUFFLE(1,1,1,1)));
            const auto third = _mm256_mul_ps(z, _mm256_permute_ps(pair, _MM_SHUFFLE(2,2,2,2)));
            auto result = _mm256_add_ps(_mm256_add_ps(first, second), third);
            // The loader validates each inverse bind as affine. Only the
            // last column carries translation, in the upper half of pair 2.
            if (j == 2) result = _mm256_add_ps(result, _mm256_blend_ps(_mm256_setzero_ps(), t, 0xf0));
            std::memcpy(static_cast<void*>(&output[i][j]), &result, sizeof result);
        }
    }
}
} // namespace
#endif

void applyInverseBinds(const AnimatedModel& model, const glm::mat4* pose, glm::mat4* output) {
#ifdef VIEWER_PALETTE_AVX
    static const bool avx = __builtin_cpu_supports("avx");
    if (avx) return applyInverseBindsAvx(model.skeleton, pose, output);
#endif
    for (std::size_t i = 0; i < model.skeleton.size(); ++i)
        output[i] = affineProduct(pose[i], model.skeleton[i].inverseBind);
}

SkinningPalette::SkinningPalette(const AnimatedModel& model, const std::vector<glm::mat4>& pose) {
    if (pose.size() != model.skeleton.size()) throw std::invalid_argument("Pose does not match skeleton");
    bones.resize(pose.size());
    applyInverseBinds(model, pose.data(), bones.data());
}

} // namespace viewer
