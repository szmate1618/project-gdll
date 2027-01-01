#pragma once

#include "audio.hpp"
#include <AL/alc.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace viewer {
// Borrows the playback device. Only the app thread may resume it, after it
// has observed the current window state and discarded expired one-shots.
class AudioSuspension {
public:
    AudioSuspension(ALCdevice* device, bool minimized, SessionLockQuery query);
    ~AudioSuspension();
    bool suspended() const { return paused_; }
    void updateWindow(bool minimized, const std::function<void()>& beforeResume);
private:
    void pause();
    void watch(SessionLockQuery query);

    ALCdevice* device_;
    std::atomic<bool> paused_{false};
    std::mutex mutex_;
    std::condition_variable wake_;
    bool locked_ = false, stopping_ = false;
    std::thread worker_;
};
} // namespace viewer
