#include "scenery_occlusion.hpp"
#include <algorithm>
#include <cmath>

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER)
#include <immintrin.h>
#define VIEWER_SCENERY_AVX2 1
#endif

namespace viewer {
namespace {
bool scalarProjection(const VisibilityBounds& b, const glm::mat4& m, glm::vec4& rect) {
    rect={1,1,-1,-1};
    for (int i=0; i<8; ++i) {
        const float x=i&1 ? b.maximum.x : b.minimum.x, y=i&2 ? b.maximum.y : b.minimum.y,
                    z=i&4 ? b.maximum.z : b.minimum.z;
        const auto clip=[&](int j) { return x*m[0][j]+y*m[1][j]+z*m[2][j]+m[3][j]; };
        const float w=clip(3);
        if (!(w>.1f)) return false;
        const float inv=1.f/w, u=clip(0)*inv, v=clip(1)*inv;
        rect.x=std::min(rect.x,u); rect.y=std::min(rect.y,v);
        rect.z=std::max(rect.z,u); rect.w=std::max(rect.w,v);
    }
    return true;
}

#ifdef VIEWER_SCENERY_AVX2
// Keep the ISA local to these functions. The dispatcher and the rest of the
// viewer must also run on hosts without AVX register state or AVX2.
__attribute__((target("avx2"))) float min8(__m256 p) {
    auto a=_mm_min_ps(_mm256_extractf128_ps(p,1),_mm256_castps256_ps128(p));
    a=_mm_min_ps(a,_mm_movehl_ps(a,a));
    return _mm_cvtss_f32(_mm_min_ss(a,_mm_shuffle_ps(a,a,1)));
}
__attribute__((target("avx2"))) bool vectorProjection(const VisibilityBounds& b, const glm::mat4& m, glm::vec4& rect) {
    const auto x=_mm256_blend_ps(_mm256_set1_ps(b.minimum.x),_mm256_set1_ps(b.maximum.x),0xaa);
    const auto y=_mm256_blend_ps(_mm256_set1_ps(b.minimum.y),_mm256_set1_ps(b.maximum.y),0xcc);
    const auto z=_mm256_blend_ps(_mm256_set1_ps(b.minimum.z),_mm256_set1_ps(b.maximum.z),0xf0);
    const auto clip=[&](int j) __attribute__((target("avx2"))) {
        return x*_mm256_set1_ps(m[0][j])+y*_mm256_set1_ps(m[1][j])+
               z*_mm256_set1_ps(m[2][j])+_mm256_set1_ps(m[3][j]);
    };
    const auto w=clip(3);
    if (!(min8(w)>.1f)) return false;
    const auto inv=_mm256_set1_ps(1)/w, u=clip(0)*inv, v=clip(1)*inv;
    rect={min8(u),min8(v),-min8(-u),-min8(-v)};
    return true;
}
#endif
} // namespace

SceneryOcclusion::Project SceneryOcclusion::selectProjection(bool scalar) {
#ifdef VIEWER_SCENERY_AVX2
    if (!scalar && __builtin_cpu_supports("avx2")) return vectorProjection;
#else
    (void)scalar;
#endif
    return scalarProjection;
}
bool SceneryOcclusion::avx2() const { return project_!=scalarProjection; }

bool SceneryOcclusion::hides(const VisibilityBounds& b) const {
    glm::vec4 r;
    if (stage_==SceneryStage::Off || !project_(b,matrix_,r) || !(r.x<1 && r.y<1 && r.z>-1 && r.w>-1)) return false;
    // Expand by two scene pixels for filtering and projection arithmetic.
    // Clipped viewport coordinates are nonnegative, so truncation gives the
    // lower tile and one comparison rounds a fractional upper edge outward.
    const auto upperTile=[](float value) {
        const int whole=static_cast<int>(value);
        return whole+(value>whole);
    };
    const int x0=int(std::max(0.f,(r.x+1)*(.5f*columns)-pad_.x));
    const int y0=int(std::max(0.f,(r.y+1)*(.5f*rows)-pad_.y));
    const int x1=upperTile(std::min(float(columns),(r.z+1)*(.5f*columns)+pad_.x));
    const int y1=upperTile(std::min(float(rows),(r.w+1)*(.5f*rows)+pad_.y));
    return coverage_.contains(x0,y0,x1,y1);
}
} // namespace viewer
