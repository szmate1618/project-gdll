#include "timings.hpp"
#include <fstream>
#include <iomanip>
#include <locale>

namespace viewer::replay {

void Timings::append(FrameTiming frame, std::int64_t tick, bool captured, std::int64_t oldest, double captureMs) {
    // Limit memory even if the sample clock stops advancing or the game runs uncapped.
    constexpr std::size_t maxFrames = 60 * 1000;
    while (!frames_.empty() && (frames_.front().tick < oldest || frames_.size() >= maxFrames)) {
        // The clip can start in a run of repeats from just before the cutoff.
        if (frames_.front().pictures) leading_ = frames_.front();
        frames_.pop_front();
    }
    frames_.push_back({frame, {}, captureMs, tick, captured ? 1 : 0});
}

void Timings::gpuTime(std::uint64_t frame, double milliseconds) {
    // A result from before F6, or an already evicted frame, must never be
    // assigned to the next picture. The query sequence includes skipped slots.
    if (frame > lastFrame()) return;
    const auto offset = lastFrame() - frame;
    if (offset >= frames_.size()) return;
    auto& sample = frames_[frames_.size()-1-offset];
    if (sample.cpu.frame == frame) sample.gpu = milliseconds;
}

std::vector<TimedFrame> Timings::snapshot(std::int64_t first, std::int64_t end, std::uint64_t last) const {
    std::vector<TimedFrame> rows;
    rows.reserve(frames_.size()+1);
    auto leading = leading_;
    for (const auto& frame : frames_) {
        if (frame.cpu.frame > last || frame.tick >= end) break;
        if (frame.tick < first) {
            if (frame.pictures) leading = frame;
            continue;
        }
        rows.push_back(frame);
    }
    // Work backwards from the pinned video end. Only a new capture replaces
    // the displayed image. Extra renders at 30 Hz do not consume video frames.
    auto next = end;
    for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
        if (it->pictures) {
            it->pictures = next - it->tick;
            next = it->tick;
        }
        it->tick -= first;
    }
    if (next > first && leading && leading->tick < first) {
        leading->tick = 0;
        leading->pictures = next - first;
        rows.insert(rows.begin(), *leading);
    }
    return rows;
}

void writeTimings(const std::filesystem::path& path, const std::vector<TimedFrame>& frames, int fps) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.imbue(std::locale::classic());
    out.open(path, std::ios::binary);
    out << "video_frame,video_ms,video_frames,frame,frame_ms,fps,cpu_simulation_ms,cpu_preparation_ms,"
           "cpu_render_ms,cpu_replay_ms,gpu_ms,queue_ms,presentation_ms\n" << std::fixed << std::setprecision(3);
    for (const auto& row : frames) {
        const auto& t = row.cpu;
        out << row.tick << ',' << row.tick*1000./fps << ',' << row.pictures << ',' << t.frame << ','
            << t.duration << ',';
        if (t.duration > 0) out << 1000./t.duration;
        out << ',' << t.simulation << ',' << t.preparation << ',' << t.render << ',' << row.capture << ',';
        if (row.gpu) out << *row.gpu;
        out << ',' << t.queue << ',' << t.presentation << '\n';
    }
    out.close();
}
} // namespace viewer::replay
