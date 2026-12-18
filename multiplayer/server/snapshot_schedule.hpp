#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace multiplayer {

// Keep the 20 Hz per-peer stream on wall time, including during accelerated
// sleep. Spread its cost over three 60 Hz slots without moving a connected
// player's deadlines when other players join or leave.
class SnapshotSchedule {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t phases = 3;
    static constexpr auto slot = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 60));
    using Loads = std::array<std::size_t, phases>;
    using Due = std::array<bool, phases>;

    explicit SnapshotSchedule(Clock::time_point start) : start_(start) {}

    static std::size_t leastLoaded(const Loads& loads) {
        return static_cast<std::size_t>(std::min_element(loads.begin(), loads.end()) - loads.begin());
    }

    Due poll(Clock::time_point now, bool sleeping) {
        Due due{};
        const auto current = static_cast<std::uint64_t>((now - start_) / slot);
        if (sleeping != sleeping_) {
            // All peers need the time-scale change immediately.
            due.fill(true);
            sleeping_ = sleeping;
        } else {
            if (current < next_) return due;
            // After a stall send each overdue peer the latest state once.
            for (auto i = next_; i <= current && i - next_ < phases; ++i) due[i % phases] = true;
        }
        next_ = current + 1;
        return due;
    }

private:
    Clock::time_point start_;
    std::uint64_t next_ = 0;
    bool sleeping_ = false;
};
} // namespace multiplayer
