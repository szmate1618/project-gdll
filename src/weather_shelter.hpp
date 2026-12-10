#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace viewer {

// App-thread control of one rain or thunder source. Wall time keeps
// doorway fades independent of simulation speed and the PCM refill interval.
class WeatherShelter {
public:
    using Clock = std::chrono::steady_clock;
    WeatherShelter(std::uint32_t source, float outdoorGain, const std::function<bool()>& indoors,
                   Clock::time_point now);
    ~WeatherShelter();
    WeatherShelter(const WeatherShelter&) = delete;
    WeatherShelter& operator=(const WeatherShelter&) = delete;
    void update(Clock::time_point now);
    void setOutdoorGain(float gain);

private:
    void apply();
    std::uint32_t source_, filter_ = 0;
    std::function<bool()> indoors_;
    Clock::time_point lastUpdate_, nextCheck_;
    bool inside_;
    float mix_, outdoorGain_;
};

} // namespace viewer
