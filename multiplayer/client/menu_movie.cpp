#include "menu_movie.hpp"
#include "file_fingerprint.hpp"
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>

#define PL_MPEG_IMPLEMENTATION
#define PLM_BUFFER_DEFAULT_SIZE (512 * 1024)
#include <pl_mpeg.h>

namespace multiplayer {
namespace {
// This fixed shot has two strokes from one strike. Its timing, dimensions and
// no-B-frame encoding belong together. Reject incomplete or mismatched assets.
constexpr int strike = 114;
constexpr auto filmHash = "5d5c7a6d20c8b437f731eb3abb0ea0adb03156b72021391bbcfeefe4092516ad";
}

MenuMovie::MenuMovie(const std::filesystem::path& path) : worker_(&MenuMovie::decode, this, path) {}

MenuMovie::~MenuMovie() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

void MenuMovie::decode(const std::filesystem::path& path) try {
    if (viewer::storedFileSha256(path) != filmHash)
        throw std::runtime_error("unexpected Above Town video content");
#ifdef _WIN32
    auto* file = _wfopen(path.c_str(), L"rb");
#else
    auto* file = std::fopen(path.c_str(), "rb");
#endif
    if (!file) throw std::runtime_error("cannot open Above Town");
    // The video owns the streaming buffer, which in turn closes the file.
    std::unique_ptr<plm_video_t, decltype(&plm_video_destroy)> video(
        plm_video_create_with_buffer(plm_buffer_create_with_file(file, 1), 1), plm_video_destroy);
    if (plm_video_get_width(video.get()) != width || plm_video_get_height(video.get()) != height ||
        plm_video_get_framerate(video.get()) != fps)
        throw std::runtime_error("unexpected Above Town video format");
    plm_video_set_no_delay(video.get(), 1);
    for (std::int64_t i = 0; ; ++i) {
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return stop_ || !ready_; });
            if (stop_) return;
        }
        if (i && i % frames == 0) plm_video_rewind(video.get());
        auto* frame = plm_video_decode(video.get());
        if (!frame) throw std::runtime_error("incomplete Above Town video");
        {
            std::lock_guard lock(mutex_);
            if (stop_) return;
            if (i < requested_) continue; // Decode references, skip obsolete RGB uploads.
        }
        // PL_MPEG leaves alpha untouched. Each of the two buffers starts opaque.
        pending_.resize(width * height * 4, 255);
        plm_frame_to_rgba(frame, pending_.data(), width * 4);
        std::lock_guard lock(mutex_);
        pendingFrame_ = i;
        ready_ = true;
    }
} catch (const std::exception& e) {
    std::cerr << "Using the still menu background: " << e.what() << '\n';
    std::lock_guard lock(mutex_);
    failed_ = true;
}

MenuMovie::Update MenuMovie::advance(double now) {
    std::lock_guard lock(mutex_);
    if (failed_) return Update::Failed;
    if (displayedFrame_ >= 0) {
        requested_ = static_cast<std::int64_t>((now - start_) * fps + 1e-6);
        // Resume from the current shot after a suspended window or a long stall.
        if (requested_ > displayedFrame_ + 4) {
            requested_ = displayedFrame_ + 1;
            start_ = now - double(requested_) / fps;
        }
    }
    if (!ready_ || pendingFrame_ > requested_) return Update::Waiting;
    if (displayedFrame_ < 0) start_ = now;
    const auto flash = pendingFrame_ / frames * frames + strike;
    const bool lightning = displayedFrame_ < flash && pendingFrame_ >= flash;
    displayed_.swap(pending_);
    displayedFrame_ = pendingFrame_;
    ready_ = false;
    wake_.notify_one();
    return lightning ? Update::Lightning : Update::Frame;
}
} // namespace multiplayer
