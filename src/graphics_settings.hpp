#pragma once

#include <array>
#include <glm/vec2.hpp>

struct GLFWwindow;
namespace viewer {
class Renderer;
struct Model;

// Cumulative shadow-caster groups, shared by sunlight and flashlight.
enum class ShadowCasters { None, Buildings, Trees, Npcs, Objects };
inline constexpr std::array<glm::ivec2, 3> renderResolutions{{{960, 540}, {1280, 720}, {1920, 1080}}};
inline constexpr std::array<float, 5> distantSceneryDistances{{250, 500, 750, 1000, 0}}; // Metres; zero disables.
inline constexpr int distantSceneryDisabledIndex = static_cast<int>(distantSceneryDistances.size()) - 1;
inline constexpr int distantSceneryShortcutIndex = distantSceneryDisabledIndex - 1; // 1000 m.
struct GraphicsSettings {
    bool fullscreen = true; // Maximized window with its title bar visible.
    int resolution = 1, distantScenery = distantSceneryShortcutIndex;
    ShadowCasters shadowCasters = ShadowCasters::Objects;
    bool skipHighestDetail = false;
    bool ambientOcclusion = false;
    bool sceneryAtlas = false;
    bool worldShadingCache = true;
};

// Application-thread display/renderer adapter. Preserves window position and
// size across fullscreen changes. GUI pixels always follow the framebuffer.
class RuntimeGraphicsSettings {
public:
    RuntimeGraphicsSettings(GLFWwindow* window, Renderer& renderer, const Model& model, bool fullscreen,
                            glm::ivec2 resolution = {1280, 720});
    const GraphicsSettings& settings() const { return settings_; }
    glm::ivec2 renderSize() const;
    void apply(const GraphicsSettings& settings);
    void syncDistantScenery(bool enabled); // Existing F7 shortcut.
private:
    void setFullscreen(bool enabled);
    GLFWwindow* window_;
    Renderer& renderer_;
    const Model& model_; // The uploaded scene, used to index walls when enabling the cache.
    GraphicsSettings settings_;
};
} // namespace viewer
