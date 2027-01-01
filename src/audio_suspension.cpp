#include "audio_suspension.hpp"

#define AL_ALEXT_PROTOTYPES
#include <AL/alext.h>
#include <chrono>
#include <utility>
#if defined(__linux__)
#include <dlfcn.h>
#elif defined(_WIN32)
#include <windows.h>
#include <wtsapi32.h>
#endif

namespace viewer {
#if defined(__linux__)
namespace {
// Use the host's logind if present. A game built on a systemd desktop must
// still start on a machine without libsystemd or a system bus.
struct sd_bus;
struct sd_bus_error;
class LoginSession {
    void* library_ = dlopen("libsystemd.so.0", RTLD_LOCAL | RTLD_NOW);
    template<class T> T symbol(const char* name) const {
        return library_ ? reinterpret_cast<T>(dlsym(library_, name)) : nullptr;
    }
    using Open = int (*)(sd_bus**);
    using Timeout = int (*)(sd_bus*, std::uint64_t);
    using Get = int (*)(sd_bus*, const char*, const char*, const char*, const char*, sd_bus_error*, char, void*);
    using Unref = sd_bus* (*)(sd_bus*);
    Open open_ = symbol<Open>("sd_bus_open_system");
    Timeout timeout_ = symbol<Timeout>("sd_bus_set_method_call_timeout");
    Get get_ = symbol<Get>("sd_bus_get_property_trivial");
    Unref unref_ = symbol<Unref>("sd_bus_unref");
    sd_bus* bus_ = nullptr;
public:
    ~LoginSession() {
        if (bus_) unref_(bus_);
        if (library_) dlclose(library_);
    }
    std::optional<bool> locked() {
        if (!open_ || !timeout_ || !get_ || !unref_) return {};
        int value = 0;
        if (!bus_) {
            if (open_(&bus_) < 0) return {};
            if (timeout_(bus_, 100000) < 0) {
                bus_ = unref_(bus_);
                return {};
            }
        }
        // "auto" also resolves the user's graphical session for clients
        // launched by a user service outside the session's process tree.
        if (get_(bus_, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                 "org.freedesktop.login1.Session", "LockedHint", nullptr, 'b', &value) < 0) {
            bus_ = unref_(bus_);
            return {};
        }
        return value != 0;
    }
};
} // namespace
#endif

SessionLockQuery desktopSessionLock() {
#if defined(__linux__)
    return [session = std::make_shared<LoginSession>()] { return session->locked(); };
#elif defined(_WIN32)
    return []() -> std::optional<bool> {
        LPWSTR data = nullptr;
        DWORD bytes = 0;
        if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION,
                                         WTSSessionInfoEx, &data, &bytes)) return {};
        const auto* info = reinterpret_cast<const WTSINFOEXW*>(data);
        std::optional<bool> locked;
        if (bytes >= sizeof(*info) && info->Level == 1) {
            const auto flags = info->Data.WTSInfoExLevel1.SessionFlags;
            if (flags == WTS_SESSIONSTATE_LOCK || flags == WTS_SESSIONSTATE_UNLOCK)
                locked = flags == WTS_SESSIONSTATE_LOCK;
        }
        WTSFreeMemory(data);
        return locked;
    };
#else
    return {};
#endif
}

AudioSuspension::AudioSuspension(ALCdevice* device, bool minimized, SessionLockQuery query)
    : device_(device) {
    if (minimized || query) pause();
    if (query) {
        // Stay silent until the initial check completes, even on a locked launch.
        locked_ = true;
        worker_ = std::thread(&AudioSuspension::watch, this, std::move(query));
    }
}

AudioSuspension::~AudioSuspension() {
    if (!worker_.joinable()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

void AudioSuspension::watch(SessionLockQuery query) {
    using namespace std::chrono_literals;
    bool first = true;
    for (;;) {
        const auto state = query();
        std::unique_lock lock(mutex_);
        if (stopping_) return;
        // An unavailable service falls back to minimize-only. Never unmute
        // on a transient query failure after a confirmed lock.
        if (state || first) locked_ = state.value_or(false);
        first = false;
        if (locked_) pause();
        if (wake_.wait_for(lock, state ? 250ms : 5s, [this] { return stopping_; })) return;
    }
}

void AudioSuspension::pause() {
    if (paused_) return;
    alcDevicePauseSOFT(device_);
    paused_ = true;
}

void AudioSuspension::updateWindow(bool minimized, const std::function<void()>& beforeResume) {
    if (minimized == paused_) return;
    std::lock_guard lock(mutex_);
    if (minimized) pause();
    else if (!locked_) {
        beforeResume();
        alcDeviceResumeSOFT(device_);
        paused_ = false;
    }
}
} // namespace viewer
