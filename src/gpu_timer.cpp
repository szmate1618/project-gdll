#include "gpu_timer.hpp"
#include <algorithm>
#include <utility>

namespace viewer {

GpuTimer::GpuTimer(Sample sample) : sample_(std::move(sample)) {
    GLint counterBits = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &counterBits);
    supported_ = counterBits > 0;
    if (supported_) glGenQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
}

GpuTimer::~GpuTimer() {
    // Also handles scope exit if drawing throws between begin() and end().
    if (active_ != queryCount) glEndQuery(GL_TIME_ELAPSED);
    if (supported_) glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
}

std::uint64_t GpuTimer::begin() {
    if (active_ != queryCount) return frame_;
    ++frame_;
    if (!supported_) return frame_;
    collect();
    for (std::size_t offset = 0; offset < queryCount; ++offset) {
        const std::size_t index = (next_ + offset) % queryCount;
        if (pending_[index]) continue;
        glBeginQuery(GL_TIME_ELAPSED, queries_[index]);
        frames_[index] = frame_;
        active_ = index;
        next_ = (index + 1) % queryCount;
        break;
    }
    return frame_;
}

void GpuTimer::end() {
    if (active_ == queryCount) return;
    glEndQuery(GL_TIME_ELAPSED);
    pending_[active_] = true;
    active_ = queryCount;
}

void GpuTimer::collect() {
    if (!supported_) return;
    for (std::size_t index = 0; index < queryCount; ++index) {
        if (!pending_[index]) continue;
        GLint available = GL_FALSE;
        glGetQueryObjectiv(queries_[index], GL_QUERY_RESULT_AVAILABLE, &available);
        if (available == GL_FALSE) continue;
        GLuint64 nanoseconds = 0;
        // GL_QUERY_RESULT can block unless availability has already been checked.
        glGetQueryObjectui64v(queries_[index], GL_QUERY_RESULT, &nanoseconds);
        const auto ms = static_cast<double>(nanoseconds) / 1.0e6;
        interval_.total += ms;
        interval_.peak = std::max(interval_.peak,ms);
        ++interval_.samples;
        pending_[index] = false;
        if (sample_) sample_(frames_[index], ms);
    }
}

GpuInterval GpuTimer::takeInterval() {
    collect();
    return std::exchange(interval_,GpuInterval{});
}

} // namespace viewer
