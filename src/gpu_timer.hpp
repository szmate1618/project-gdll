#pragma once

#include "opengl.hpp"
#include "frame_timing.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

namespace viewer {

// Owns GL queries; construct and destroy while the rendering context is current.
// Results arrive asynchronously. Busy query slots cause a skipped measurement,
// never a wait for the GPU.
class GpuTimer {
public:
    // Called on the GL thread with the original frame number and elapsed ms.
    using Sample = std::function<void(std::uint64_t, double)>;
    explicit GpuTimer(Sample sample = {});
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    bool supported() const { return supported_; }
    // Number every frame, including those for which no query is available.
    std::uint64_t begin();
    void end();
    void collect();
    GpuInterval takeInterval();
    std::optional<double> takeAverageMilliseconds() { return takeInterval().average(); }
    // Samples collected since the last interval or average was taken.
    std::size_t samples() const { return interval_.samples; }

private:
    // Match the frame profiler. With replay readback active an uncapped
    // client can submit more than eight renders before the oldest result arrives.
    static constexpr std::size_t queryCount = 16;
    std::array<GLuint, queryCount> queries_{};
    std::array<bool, queryCount> pending_{};
    std::array<std::uint64_t, queryCount> frames_{};
    Sample sample_;
    std::uint64_t frame_ = 0;
    std::size_t active_ = queryCount;
    std::size_t next_ = 0;
    GpuInterval interval_;
    bool supported_ = false;
};

} // namespace viewer
