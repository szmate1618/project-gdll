#pragma once

#include "flashlight.hpp"
#include "opengl.hpp"
#include <filesystem>

namespace viewer {

// World-space motes animated from vertex IDs. No per-particle CPU state.
class FlashlightDust {
public:
    explicit FlashlightDust(const std::filesystem::path& directory);
    ~FlashlightDust();
    FlashlightDust(const FlashlightDust&) = delete;
    FlashlightDust& operator=(const FlashlightDust&) = delete;
    void draw(const Camera& camera, const glm::mat4& projection, const FlashlightView& light,
              const NightLighting& settings, float nightBlend, double seconds, int height) const;

private:
    GLuint program_ = 0, vao_ = 0;
    GLint projectionView_, eye_, time_, lightPosition_, lightDirection_, cone_, pixelScale_, intensity_;
};

} // namespace viewer
