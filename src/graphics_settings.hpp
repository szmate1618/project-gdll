#pragma once

#include "sun_lighting.hpp"
#include "window_mode.hpp"
#include <array>
#include <cstdint>
#include <glm/vec2.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

struct GLFWwindow;
namespace viewer {
class BirdRenderer;
class Camera;
class Renderer;
class StreetlightRenderer;
class VehicleLayer;
struct Model;

// Cumulative shadow-caster groups, shared by sunlight and flashlight.
enum class ShadowCasters { None, Buildings, Trees, Npcs, Objects };
enum class AmbientOcclusionQuality { BakedOnly, BakedCars, Balanced, Full };
inline constexpr std::array<std::string_view, 4> ambientOcclusionNames{"baked-only", "baked-cars", "balanced", "full"};
inline AmbientOcclusionQuality parseAmbientOcclusion(std::string_view value) {
    for (std::size_t i = 0; i < ambientOcclusionNames.size(); ++i)
        if (ambientOcclusionNames[i] == value) return static_cast<AmbientOcclusionQuality>(i);
    throw std::invalid_argument("Ambient occlusion must be baked-only, baked-cars, balanced or full");
}
// In slider order. The first two levels also select the inexpensive material
// paths in basic.frag. Cached and Full share the same close-up finishes.
enum class CosmeticDetail { Off, Low, Cached, Full };
inline constexpr std::array<std::string_view, 4> cosmeticDetailNames{"off", "low", "cached", "full"};
inline CosmeticDetail parseCosmeticDetail(std::string_view value) {
    for (std::size_t i = 0; i < cosmeticDetailNames.size(); ++i)
        if (cosmeticDetailNames[i] == value) return static_cast<CosmeticDetail>(i);
    throw std::invalid_argument("Cosmetic detail must be off, low, cached or full");
}
inline constexpr std::array<glm::ivec2, 3> renderResolutions{{{960, 540}, {1280, 720}, {1920, 1080}}};
inline std::string resolutionName(int index) {
    const auto size = renderResolutions.at(index);
    return std::to_string(size.x) + "x" + std::to_string(size.y);
}
inline int parseRenderResolution(std::string_view value) {
    for (int i = 0; i < static_cast<int>(renderResolutions.size()); ++i)
        if (value == resolutionName(i)) return i;
    throw std::runtime_error("--resolution requires 960x540, 1280x720 or 1920x1080");
}
inline constexpr std::array<float, 5> distantSceneryDistances{{250, 500, 750, 1000, 0}}; // Metres; zero disables.
inline constexpr int distantSceneryDisabledIndex = static_cast<int>(distantSceneryDistances.size()) - 1;
inline constexpr int distantSceneryShortcutIndex = distantSceneryDisabledIndex - 1; // 1000 m.
// Maximum range in metres for other cars. Zero also turns off their lens glow.
inline constexpr std::array<int, 5> remoteHeadlightRanges{0, 2, 10, 30, 60};
inline int remoteHeadlightRangeIndex(std::int64_t meters) {
    for (std::size_t i = 0; i < remoteHeadlightRanges.size(); ++i)
        if (remoteHeadlightRanges[i] == meters) return static_cast<int>(i);
    throw std::invalid_argument("Invalid remote headlight range");
}
inline constexpr int maxGpuQueueLimit = 3;
// The menu offers presets. Keep custom viewer CLI sizes valid when saving
// or reapplying unrelated settings.
inline constexpr bool validSunShadowResolution(std::int64_t pixels) {
    return pixels >= 256 && pixels <= 8192;
}
inline int parseGpuQueueLimit(std::string_view value) {
    if (value.size() != 1 || value[0] < '0' || value[0] > '0' + maxGpuQueueLimit)
        throw std::invalid_argument("--gpu-queue-limit requires 0 (driver), 1, 2 or 3 frames");
    return value[0] - '0';
}
struct GraphicsSettings {
    WindowMode windowMode = WindowMode::Maximized;
    OpenGLVersion openGLVersion = OpenGLVersion::Auto; // Startup only. Never save a detected hardware version here.
    int resolution = 1, distantScenery = distantSceneryShortcutIndex;
    glm::ivec2 renderSize() const { return renderResolutions.at(resolution); }
    ShadowCasters shadowCasters = ShadowCasters::Objects;
    bool skipHighestDetail = false;
    AmbientOcclusionQuality ambientOcclusion = AmbientOcclusionQuality::BakedOnly;
    bool vehicleLighting = true;
    int remoteHeadlightRange = remoteHeadlightRanges.back();
    bool sceneryAtlas = false;
    CosmeticDetail cosmeticDetail = CosmeticDetail::Cached;
    bool predictiveScenery = true;
    int gpuQueueLimit = 0; // Maximum outstanding frames. Zero leaves scheduling to the driver.
    int sunShadowResolution = SunLighting::shadowResolution; // Pixels per side.
};

// Shared by initial scene setup and live menu changes. Window mode and
// presentation size belong to the application, outside the renderer.
void applyRendererSettings(Renderer& renderer, const Model& model, const GraphicsSettings& settings);

// Once at scene load, after vehicle assets are available and before the
// application selects its render size. The optional lamp layer is borrowed
// for preparing external player shaders, until setStreetlights or destruction.
const StreetlightRenderer* initializeRendererSettings(Renderer& renderer, const Model& model,
    const GraphicsSettings& settings, const Camera& camera, const VehicleLayer& vehicles, BirdRenderer* birds = nullptr);

// Application-thread display/renderer adapter. Preserves window position and
// size across fullscreen changes. GUI pixels always follow the framebuffer.
class RuntimeGraphicsSettings {
public:
    RuntimeGraphicsSettings(GLFWwindow* window, Renderer& renderer, const Model& model, const GraphicsSettings& startup);
    const GraphicsSettings& settings() const { return settings_; }
    glm::ivec2 renderSize() const;
    void apply(const GraphicsSettings& settings);
    void syncDistantScenery(bool enabled); // Existing F7 shortcut.
private:
    WindowModeController window_;
    Renderer& renderer_;
    const Model& model_; // The uploaded scene, used to index walls when enabling the cache.
    GraphicsSettings settings_;
};
} // namespace viewer
