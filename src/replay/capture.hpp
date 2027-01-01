#pragma once

#include "history.hpp"
#include <filesystem>
#include <array>

namespace viewer {
class Hud;
class ReticleOverlay;
namespace replay {
struct Sample {
    std::int64_t tick = 0;
    std::shared_ptr<Overlay> overlay;
    Bytes pixels;
};

// All calls and destruction take place on the application's GL thread.
// A readback is mapped only after its fence signals.
class Capture {
public:
    Capture(const std::filesystem::path& shaders, Format format, bool hud);
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;
    bool full() const { return pending_ == slots_.size(); }
    HudRecording* scene(GLuint texture, const PresentationViewport& viewport,
                        std::optional<Reticle> reticle, std::int64_t tick);
    // Called after the matching live HUD draw, before the next poll.
    void appendBackdrop();
    void overlay(const Overlay& frame, Hud& hud, ReticleOverlay& reticle);
    std::optional<Sample> poll();
private:
    struct Target {
        GLuint framebuffer = 0, texture = 0;
        int width = 0, height = 0;
        void bind(int w, int h);
        ~Target();
    };
    struct Slot {
        GLuint buffer = 0;
        GLsync fence = nullptr;
        Sample sample;
        ~Slot();
    };
    void enqueue(GLuint texture, glm::vec4 rectangle, Sample sample);
    Format format_;
    int width_, height_;
    GLuint vao_ = 0, program_ = 0;
    GLint rect_ = -1;
    Target packed_, native_;
    std::array<Slot, 5> slots_{};
    std::size_t first_ = 0, pending_ = 0;
};
} // namespace replay
} // namespace viewer
