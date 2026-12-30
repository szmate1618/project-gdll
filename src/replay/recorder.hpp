#pragma once
#include "options.hpp"
#include "camera.hpp"
#include "frame_timing.hpp"
#include "presentation_viewport.hpp"
#include <chrono>
#include <filesystem>
#include <memory>

namespace viewer {
class GpuTimer;
class Hud;
class ReticleOverlay;
struct HudState;

namespace replay {
struct Reticle {
    Camera::ViewMode mode;
    float spread;
    glm::vec2 center{};
};

// Owned by a graphical session. Destroy on its GL thread before the HUD,
// reticle, or borrowed scene textures. Export jobs finish before teardown.
class Recorder {
public:
    Recorder(Hud& hud, ReticleOverlay& reticle, const std::filesystem::path& shaders,
             Options options, bool interactive, std::filesystem::path output = {});
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;
    bool key(int code, int action, int modifiers);
    // Omit time from the first pause until the next gameplay frame.
    void pause(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    // Called after beginOverlay and before either the reticle or RmlUi.
    void begin(unsigned int scene, const PresentationViewport& viewport, std::optional<Reticle> reticle,
               std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void drawHud(HudState& state, int width, int height);
    // Complete each render after presentation. GPU samples can arrive later,
    // out of order, or never. Use the frame number returned by GpuTimer::begin.
    void endFrame(FrameTiming timing);
    void gpuTime(std::uint64_t frame, double milliseconds);
    bool busy() const;
    // Finish on normal session exit. Propagate a failed --save-replay to
    // the CLI while keeping interactive failures local to the recorder.
    void finish(GpuTimer* timer = nullptr);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace replay
} // namespace viewer
