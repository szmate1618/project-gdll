#pragma once
#include "capture.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace viewer::replay {
// Pins one immutable history snapshot. The application feeds the HUD
// readback queue. Only the worker touches FFmpeg and the filesystem.
class Export {
public:
    Export(Clip clip, Mode mode, Format format, const std::filesystem::path& shaders,
           std::filesystem::path directory);
    ~Export();
    Export(const Export&) = delete;
    Export& operator=(const Export&) = delete;
    // Empty while in progress, final user-facing message on completion.
    std::string update(Hud& hud, ReticleOverlay& reticle);
    int progress() const;
private:
    void run();
    void save(const std::filesystem::path& path);
    void writeOverlay(const std::filesystem::path& path);
    Clip clip_;
    Mode mode_;
    Format format_;
    std::filesystem::path directory_;
    std::unique_ptr<Capture> renderer_;
    std::size_t next_ = 0;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<Bytes> queue_;
    std::string result_;
    bool cancelled_ = false, failed_ = false;
    std::thread worker_;
};
} // namespace viewer::replay
