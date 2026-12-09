#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include "opengl.hpp"

#include "camera.hpp"
#include "night_lighting.hpp"

namespace viewer {
struct VisibilityBounds;

// One instanced batch of camera-facing streaks. Static seeds are wrapped through
// a world-space volume around the eyes by the vertex shader; no CPU simulation,
// particle collisions, or scene depth writes. All distances are meters.
class RainRenderer {
public:
    // Draw static shelter geometry in the supplied region using the active
    // height program and its model-matrix uniform. Called only on cache misses.
    using DrawShelter = std::function<void(const VisibilityBounds&, GLint)>;
    RainRenderer(const std::filesystem::path& shaderDirectory, DrawShelter drawShelter);
    ~RainRenderer();
    RainRenderer(const RainRenderer&) = delete;
    RainRenderer& operator=(const RainRenderer&) = delete;

    // Draw into the caller's framebuffer using its existing depth buffer.
    // Restores framebuffer, viewport, texture, program, VAO, blend, depth and culling state.
    // nightBlend is in [0, 1], from full daylight to the fixed night palette.
    void draw(const Camera& camera, float aspect, double seconds, float nightBlend,
              const NightLighting& lighting);

private:
    void createShelterMap(const std::filesystem::path& shaderDirectory);
    void updateShelterMap(glm::vec3 eye);
    void release() noexcept;
    DrawShelter drawShelter_;
    std::optional<glm::vec3> shelterCenter_;
    GLuint shelterProgram_ = 0, shelterFramebuffer_ = 0, shelterTexture_ = 0;
    GLint shelterModelLocation_, shelterWriteLocation_, shelterReadLocation_, shelterTextureLocation_;
    static constexpr GLsizei streakCount = 3000;
    GLuint program_ = 0, vao_ = 0, seeds_ = 0;
    GLint viewLocation_, projectionLocation_, eyeLocation_, timeLocation_;
    GLint nightBlendLocation_, lightPositionLocation_, directionLocation_, colorLocation_, coneLocation_;
};

} // namespace viewer
