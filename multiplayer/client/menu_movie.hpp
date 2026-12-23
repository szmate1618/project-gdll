#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace multiplayer {
// The title sequence is authored at 30 Hz. Only the worker touches the codec.
// The UI owns the displayed frame until it asks for another one.
class MenuMovie {
public:
    static constexpr int width = 1280, height = 720, fps = 30, frames = 17 * fps;
    explicit MenuMovie(const std::filesystem::path& path);
    ~MenuMovie();
    MenuMovie(const MenuMovie&) = delete;
    MenuMovie& operator=(const MenuMovie&) = delete;

    // Monotonic UI time in seconds. Never wait for I/O or decoding.
    enum class Update { Waiting, Frame, Lightning, Failed };
    Update advance(double now);
    const std::vector<std::uint8_t>& pixels() const { return displayed_; }

private:
    void decode(const std::filesystem::path& path);
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false, ready_ = false, failed_ = false;
    std::int64_t requested_ = 0, pendingFrame_ = -1, displayedFrame_ = -1;
    double start_ = 0;
    std::vector<std::uint8_t> pending_, displayed_;
    std::thread worker_;
};
} // namespace multiplayer
