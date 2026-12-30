#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace viewer {

// Wall times in milliseconds. Render includes the HUD and replay capture.
// Frame duration includes the queue, presentation and time between iterations.
struct FrameTiming {
    std::uint64_t frame = 0;
    double duration = 0, simulation = 0, preparation = 0, render = 0, queue = 0, presentation = 0;
};

// One title/diagnostics interval. GPU results use their own asynchronous count.
struct FrameInterval {
    std::size_t frames = 0;
    double elapsed = 0, simulation = 0, render = 0, presentation = 0;
    FrameTiming worst;

    void add(const FrameTiming& t) {
        ++frames;
        elapsed += t.duration;
        simulation += t.simulation;
        render += t.render;
        presentation += t.presentation;
        if (t.duration > worst.duration) worst = t;
    }
    double fps() const { return elapsed > 0 ? 1000. * frames / elapsed : 0; }
};

struct GpuInterval {
    std::size_t samples = 0;
    double total = 0, peak = 0;
    std::optional<double> average() const {
        if (!samples) return {};
        return total / samples;
    }
};
} // namespace viewer
