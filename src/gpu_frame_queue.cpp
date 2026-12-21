#include "gpu_frame_queue.hpp"
#include <stdexcept>

namespace viewer {
GpuFrameQueue::~GpuFrameQueue() {
    while (count_) releaseOldest();
}

void GpuFrameQueue::releaseOldest() {
    glDeleteSync(fences_[first_]);
    first_ = (first_ + 1) % maxGpuQueueLimit;
    --count_;
}

void GpuFrameQueue::setLimit(int frames) {
    if (frames < 0 || frames > maxGpuQueueLimit)
        throw std::invalid_argument("Invalid GPU queue limit");
    limit_ = frames;
    if (!limit_) {
        while (count_) releaseOldest();
    }
}

void GpuFrameQueue::waitForSlot() {
    // Lowering the limit may require retiring more than one previous frame.
    while (limit_ && count_ >= limit_) {
        // Swap or glFlush already submitted this fence at the end of its frame.
        const auto result = glClientWaitSync(fences_[first_], 0, GL_TIMEOUT_IGNORED);
        if (result != GL_CONDITION_SATISFIED && result != GL_ALREADY_SIGNALED)
            throw std::runtime_error("Failed to wait for a GPU frame");
        releaseOldest();
    }
}

void GpuFrameQueue::markSubmitted() {
    if (!limit_) return;
    if (count_ >= limit_) throw std::logic_error("GPU frame submitted without a free slot");
    const auto fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!fence) throw std::runtime_error("Failed to fence a GPU frame");
    fences_[(first_ + count_) % maxGpuQueueLimit] = fence;
    ++count_;
}
} // namespace viewer
