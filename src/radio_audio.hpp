#pragma once
#include "vehicle_radio.hpp"
#include <cstdint>
#include <filesystem>

namespace viewer {
// The caller owns the current OpenAL context. All cars tune to the same
// station, so a voice can change position or move into the cabin mid-loop.
class RadioAudio {
public:
    explicit RadioAudio(const std::filesystem::path& path) : path_(path) {}
    RadioAudio(const RadioAudio&) = delete;
    RadioAudio& operator=(const RadioAudio&) = delete;
    ~RadioAudio();
    void update(const CarRadioMix& mix, double seconds, bool underwater);
    std::size_t playing() const { return playing_; }
private:
    void load();
    std::filesystem::path path_;
    std::uint32_t buffer_ = 0, filter_ = 0;
    std::array<std::uint32_t, CarRadioMix::capacity> sources_{};
    std::array<float, CarRadioMix::capacity> clarity_{};
    std::size_t playing_ = 0;
    int rate_ = 0, frames_ = 0;
};
} // namespace viewer
