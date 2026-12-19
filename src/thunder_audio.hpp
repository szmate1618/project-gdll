#pragma once

#include "weather_shelter.hpp"
#include <filesystem>
#include <optional>

namespace viewer {
struct LightningStrike;

// One pending arrival and one playing tail, even during accelerated sleep.
// The caller owns the current OpenAL context throughout playback.
class ThunderAudio {
public:
    using Clock = WeatherShelter::Clock;
    ThunderAudio(const std::filesystem::path& directory, const std::function<bool()>& indoors)
        : directory_(directory), indoors_(indoors) {}
    void strike(const LightningStrike& strike, Clock::time_point now);
    bool active() const { return pending_ || voice_; }
    void update(Clock::time_point now);

private:
    struct Arrival {
        Clock::time_point due;
        const char* file;
        float gain, pitch;
    };
    struct Voice {
        // Keep this nested type default-constructible for optional::emplace on Clang.
        Voice() noexcept = default;
        std::uint32_t source = 0, buffer = 0;
        std::optional<WeatherShelter> shelter;
        ~Voice();
    };
    void play(const Arrival& arrival, Clock::time_point now);

    std::filesystem::path directory_;
    std::function<bool()> indoors_;
    std::optional<std::uint32_t> lastSeed_;
    std::optional<Arrival> pending_;
    std::optional<Voice> voice_;
};
} // namespace viewer
