#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include "opengl.hpp"

#include "camera.hpp"
#include "lightning_renderer.hpp"
#include "night_lighting.hpp"
#include "rain_effects.hpp"

namespace viewer {
struct VisibilityBounds;

// Shared by streaks, ground impacts and tire spray. Each car contributes one
// beam. The local flashlight has its own slot outside the remote limit.
struct RainBeams {
    static constexpr int nearbyCars = 2, nearbyFlashlights = 2;
    static constexpr int capacity = nearbyCars + nearbyFlashlights + 1;
    std::array<glm::vec4, capacity> positions;  // xyz in world meters, w faded exposure times lamp count
    std::array<glm::vec4, capacity> directions; // xyz unit direction, w headlight range or 0 for flashlights
    std::array<glm::vec4, capacity> shapes{};   // Same down axis and spread as the surface shader
    int count = 0;
};

struct TireSpray {
    static constexpr int maxCars = 4;
    static constexpr int particlesPerWheel = 48;
    std::array<glm::vec4, maxCars * 4> wheels; // World tire bottoms and stable phase offsets.
    std::array<glm::vec4, maxCars> motion;    // Velocity in m/s and camera fade.
    int count = 0;
};

// GPU-animated streaks, impacts and tire spray reuse the same seeds
// and cached top-down height map. All distances are in meters.
class RainRenderer {
public:
    // Called only on cache misses. The second uniform selects ground instead
    // of shelter geometry. A negative location disables ground draws.
    // Returns whether any roof candidates were submitted.
    using DrawSurfaces = std::function<bool(const VisibilityBounds&, GLint, GLint)>;
    RainRenderer(const std::filesystem::path& shaderDirectory, DrawSurfaces drawSurfaces, RainEffects effects = {});
    ~RainRenderer();
    RainRenderer(const RainRenderer&) = delete;
    RainRenderer& operator=(const RainRenderer&) = delete;

    bool splashesEnabled() const { return splashes_.program != 0; }
    bool tireSprayEnabled() const { return spray_.program != 0; }
    bool roofRunoffEnabled() const { return runoff_.program != 0; }

    // Let wet asphalt sample the same roof map before the particle pass.
    class PuddleBinding {
    public:
        PuddleBinding(RainRenderer& rain, glm::vec3 eye, GLint map, GLint shelter, GLint time, double seconds);
        ~PuddleBinding();
        PuddleBinding(const PuddleBinding&) = delete;
        PuddleBinding& operator=(const PuddleBinding&) = delete;
    private:
        GLint texture_, sampler_;
    };

    // Bolts draw behind the town in the sky pass, before foreground rain.
    LightningRenderer lightning;

    // Draw into the caller's framebuffer using its existing depth buffer.
    // Restores framebuffer, viewport, texture, program, VAO, blend, depth and culling state.
    // nightBlend is in [0, 1], from full daylight to the fixed night palette.
    void draw(const Camera& camera, float aspect, double seconds, float nightBlend,
              const NightLighting& lighting, const RainBeams& beams, const TireSpray& spray = {},
              float intensity = 1.f);

private:
    void createShelterMap(const std::filesystem::path& shaderDirectory);
    void updateShelterMap(glm::vec3 eye);
    void release() noexcept;
    struct Pass {
        GLuint program = 0;
        GLint view, projection, eye, time, shelter, map;
        GLint nightBlend, beamCount, positions, directions, shapes, color, cone;
        void init(const std::filesystem::path& directory, const char* vertex, std::string definitions = {});
    };
    Pass streaks_{}, splashes_{}, spray_{}, runoff_{};
    GLint runoffIntensity_ = -1;
    bool hasShelter_ = false;
    GLint wheels_ = -1, motion_ = -1;
    DrawSurfaces drawSurfaces_;
    std::optional<glm::vec3> shelterCenter_;
    GLuint shelterProgram_ = 0, shelterFramebuffer_ = 0, shelterTexture_ = 0;
    GLint shelterModelLocation_, shelterWriteLocation_, groundLocation_ = -1;
    static constexpr GLsizei streakCount = 3000;
    static constexpr GLsizei splashCount = 512;
    static constexpr GLsizei runoffSide = 32; // 24 m square with probes every four shelter texels.
    GLuint vao_ = 0, seeds_ = 0;
};

} // namespace viewer
