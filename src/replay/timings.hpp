#pragma once
#include "frame_timing.hpp"
#include <deque>
#include <filesystem>
#include <optional>
#include <vector>

namespace viewer::replay {

// One row per rendered frame, including renders between video samples.
// A captured image owns [tick, tick + pictures), including repeated pictures.
struct TimedFrame {
    FrameTiming cpu;
    std::optional<double> gpu;
    double capture = 0; // Milliseconds inside the render interval.
    std::int64_t tick = 0, pictures = 0;
};

// Owned by the render thread. Snapshot copies only numbers to the movie worker.
class Timings {
public:
    void append(FrameTiming frame, std::int64_t tick, bool captured, std::int64_t oldest, double captureMs);
    void gpuTime(std::uint64_t frame, double milliseconds);
    std::uint64_t lastFrame() const { return frames_.empty() ? 0 : frames_.back().cpu.frame; }
    std::vector<TimedFrame> snapshot(std::int64_t first, std::int64_t end, std::uint64_t last) const;
private:
    std::deque<TimedFrame> frames_;
    std::optional<TimedFrame> leading_;
};

void writeTimings(const std::filesystem::path& path, const std::vector<TimedFrame>& frames, int fps);
} // namespace viewer::replay
