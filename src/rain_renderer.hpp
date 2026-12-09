#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include "opengl.hpp"

#include "camera.hpp"
#include "lightning_renderer.hpp"
#include "night_lighting.hpp"

namespace viewer {
struct VisibilityBounds;

// GPU-animated streaks and optional ground impacts reuse the same seeds
// and cached top-down height map. All distances are in meters.
class RainRenderer {
public:
    // Called only on cache misses. The second uniform selects ground instead
    // of shelter geometry. A negative location disables ground draws.
    using DrawSurfaces = std::function<void(const VisibilityBounds&, GLint, GLint)>;
    RainRenderer(const std::filesystem::path& shaderDirectory, DrawSurfaces drawSurfaces, bool splashes = true);
    ~RainRenderer();
    RainRenderer(const RainRenderer&) = delete;
    RainRenderer& operator=(const RainRenderer&) = delete;

    bool splashesEnabled() const { return splashes_.program != 0; }

    // Bolts draw behind the town in the sky pass, before foreground rain.
    LightningRenderer lightning;

    // Draw into the caller's framebuffer using its existing depth buffer.
    // Restores framebuffer, viewport, texture, program, VAO, blend, depth and culling state.
    // nightBlend is in [0, 1], from full daylight to the fixed night palette.
    void draw(const Camera& camera, float aspect, double seconds, float nightBlend,
              const NightLighting& lighting);

private:
    void createShelterMap(const std::filesystem::path& shaderDirectory);
    void updateShelterMap(glm::vec3 eye);
    void release() noexcept;
    struct Pass {
        GLuint program = 0;
        GLint view, projection, eye, time, shelter, map;
        GLint nightBlend, lightPosition, direction, color, cone;
        void init(const std::filesystem::path& directory, bool splashes);
    };
    Pass streaks_{}, splashes_{};
    DrawSurfaces drawSurfaces_;
    std::optional<glm::vec3> shelterCenter_;
    GLuint shelterProgram_ = 0, shelterFramebuffer_ = 0, shelterTexture_ = 0;
    GLint shelterModelLocation_, shelterWriteLocation_, groundLocation_ = -1;
    static constexpr GLsizei streakCount = 3000;
    static constexpr GLsizei splashCount = 512;
    GLuint vao_ = 0, seeds_ = 0;
};

} // namespace viewer
