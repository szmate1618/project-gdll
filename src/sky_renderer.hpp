#pragma once

#include "day_night.hpp"
#include "opengl.hpp"
#include <filesystem>
#include <memory>

namespace viewer {

class CloudRenderer;

// Shared by the gradient, sun/moon, stars and cloud programs.
struct SkyFog {
    glm::vec3 horizon;
    glm::vec3 ground;
    glm::vec2 haze;
    SkyFog(glm::vec3 horizon, const Atmosphere& atmosphere, float eyeY);
};

struct SkyFogUniforms {
    GLint horizon, ground, haze;
    void locate(GLuint program);
    void set(const SkyFog& fog) const;
};

// Called in the background pass with depth fixed at the clear value and
// culling disabled. The caller binds its next program and VAO.
class SkyRenderer {
public:
    explicit SkyRenderer(const std::filesystem::path& shaders, bool clouds = false);
    ~SkyRenderer();
    SkyRenderer(const SkyRenderer&) = delete;
    SkyRenderer& operator=(const SkyRenderer&) = delete;

    bool cloudsEnabled() const { return bool(clouds_); }
    void draw(const glm::mat4& view, const glm::mat4& projection, const DayNightLighting& lighting,
              const SkyFog& fog, float overcast, double seconds = 0.0, float cloudOpacity = 1.f) const;

private:
    std::unique_ptr<CloudRenderer> clouds_;
    GLuint sky_ = 0, disc_ = 0, stars_ = 0, vao_ = 0;
    SkyFogUniforms skyFog_, discFog_, starFog_;
    GLint rays_, zenith_, light_, glow_, gridStep_;
    GLint discProjection_, discLight_, discColor_;
    GLint starProjection_, starMoon_, starBrightness_;
};

} // namespace viewer
