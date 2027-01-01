#pragma once
#include "video.hpp"
#include "recorder.hpp"
#include "timings.hpp"
#include "gui/hud_recording.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace viewer::replay {

struct Overlay {
    PresentationViewport viewport;
    std::optional<Reticle> reticle;
    HudRecording hud;
    std::array<std::uint16_t,HudBackdrop::maxGroups> opacity{}; // IEEE binary16 from the scene PBO
};

struct Frame {
    Packet video;
    std::shared_ptr<const Overlay> overlay;
};

struct Clip {
    std::vector<Packet> video; // Includes decoding lead-in.
    std::vector<std::shared_ptr<const Overlay>> overlays;
    std::vector<TimedFrame> timings;
    std::size_t skip = 0;
    std::size_t frames() const { return video.size() - skip; }
};

// A rolling sequence of keyframe groups. Keep the one group straddling
// the cutoff for decoding, then exclude its extra frames from both tracks.
class History {
public:
    explicit History(int fps) : limit_(60*fps), interval_(fps) {}
    void push(Frame frame) {
        if (frame.video.key()) boundaries_.push_back(total_);
        if (boundaries_.empty() || total_ - boundaries_.back() >= 2*interval_)
            throw std::runtime_error("Replay encoder did not provide regular H.264 keyframes");
        frames_.push_back(std::move(frame));
        ++total_;
        if (boundaries_.size() > 1 && total_ - boundaries_[1] >= limit_) {
            const auto count = boundaries_[1] - boundaries_.front();
            boundaries_.pop_front();
            frames_.erase(frames_.begin(), frames_.begin()+count);
        }
    }
    std::size_t total() const { return total_; }
    Clip snapshot(Mode mode) const {
        Clip clip;
        clip.skip = frames_.size() > limit_ ? frames_.size() - limit_ : 0;
        clip.video.reserve(frames_.size());
        if (mode != Mode::Clean) clip.overlays.reserve(frames_.size()-clip.skip);
        for (const auto& frame : frames_) {
            clip.video.push_back(frame.video);
            if (mode != Mode::Clean && clip.video.size() > clip.skip)
                clip.overlays.push_back(frame.overlay);
        }
        return clip;
    }
private:
    const std::size_t limit_, interval_;
    std::size_t total_ = 0;
    std::deque<Frame> frames_;
    std::deque<std::size_t> boundaries_;
};
} // namespace viewer::replay
