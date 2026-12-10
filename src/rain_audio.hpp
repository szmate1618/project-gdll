#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace viewer {

// App-thread control of a single streaming OpenAL source. Wall time keeps
// doorway fades independent of simulation speed and the PCM refill interval.
class RainAudio {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr float outdoorGain = .4f;
    RainAudio(std::uint32_t source, const std::function<bool()>& indoors, Clock::time_point now);
    ~RainAudio();
    RainAudio(const RainAudio&) = delete;
    RainAudio& operator=(const RainAudio&) = delete;
    void update(Clock::time_point now);
    void setIntensity(float intensity);

private:
    void apply();
    std::uint32_t source_, filter_ = 0;
    std::function<bool()> indoors_;
    Clock::time_point lastUpdate_, nextCheck_;
    bool inside_;
    float mix_, intensity_ = 1.f;
};

} // namespace viewer
