#pragma once

#include <glm/glm.hpp>

namespace viewer {

// Linear RGB intensities. Direction points from the surface toward the sun in
// the runtime frame (X east, Y up, Z south); distances are world-space meters.
struct SunLighting {
    glm::vec3 direction{-0.4f, 0.85f, 0.3f};
    // Warm direct light and cool skylight share the same light budget.
    glm::vec3 color{1.01f, 0.78f, 0.52f};
    glm::vec3 skyAmbient{0.171f, 0.247f, 0.427f};
    glm::vec3 groundAmbient{0.091f, 0.104f, 0.129f};
    static constexpr int shadowResolution = 3072;
    static constexpr float shadowDistance = 120.0f;
    static constexpr float shadowFadeStart = 90.0f;
};

struct SunShadowView {
    glm::mat4 view{1};
    glm::mat4 projection{1};
    glm::mat4 projectionView() const { return projection * view; }
};

// Only the caster query and raster scissor are cropped. The texture and
// light transform used for sampling remain fixed and texel-snapped.
struct SunReceiverRegion {
    glm::mat4 query{1};
    glm::ivec4 scissor{}; // bottom-left X/Y, width, height in shadow texels
};
SunReceiverRegion sunReceiverRegion(const SunShadowView& light, int resolution, glm::vec3 eye,
                                    const glm::mat4& view, const glm::mat4& projection);

// Fixed-size coverage independent of camera yaw/FOV. Snap the light's X/Y
// origin to texels to avoid shadow swimming while walking. Include upstream
// casters beyond the receiver sphere, even when outside the camera frustum.
SunShadowView sunShadowView(glm::vec3 eye, glm::vec3 sunDirection,
                            int resolution = SunLighting::shadowResolution);

} // namespace viewer
