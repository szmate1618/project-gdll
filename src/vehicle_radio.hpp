#pragma once
#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <optional>

namespace viewer {
class VehicleLayer;
struct VehicleConfig;
struct VehiclePose;

// The same dashboard position and audible radius (world metres) drive local
// playback and simulation hearing, regardless of the listener's audio settings.
struct CarRadioSource {
    static constexpr float maxRange = 24;
    glm::vec3 position;
    float openness;
    float range() const { return glm::mix(10.f, maxRange, openness); }
};
CarRadioSource carRadioSource(const VehicleConfig& config, const VehiclePose& pose);

struct CarRadioMix {
    struct Speaker {
        glm::vec3 position{0}; // World metres outside, listener-relative zero in the cabin.
        float gain = 0, clarity = 1;
        bool interior = false;
    };
    std::optional<bool> cabinPower; // The shared switch stays visible even on muted clients.
    static constexpr std::size_t capacity = 4;
    std::array<Speaker, capacity> speakers{}; // Loudest first. Zero gain ends the list.
};

CarRadioMix carRadioMix(const VehicleLayer& cars, glm::vec3 listener,
                        std::optional<std::size_t> cabin, bool audible = true);
} // namespace viewer
