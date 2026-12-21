#pragma once

#include "graphics_settings.hpp"
#include "opengl.hpp"
#include <array>

namespace viewer {

// One OpenGL context. Mark each submitted frame before swap/flush and wait
// for space before starting another. Destroy with that context current.
class GpuFrameQueue {
public:
    GpuFrameQueue() = default;
    ~GpuFrameQueue();
    GpuFrameQueue(const GpuFrameQueue&) = delete;
    GpuFrameQueue& operator=(const GpuFrameQueue&) = delete;

    int limit() const { return limit_; }
    void setLimit(int frames);
    void waitForSlot();
    void markSubmitted();

private:
    void releaseOldest();
    std::array<GLsync, maxGpuQueueLimit> fences_{};
    int limit_ = 0, first_ = 0, count_ = 0;
};

} // namespace viewer
