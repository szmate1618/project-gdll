#pragma once

#include <glm/vec3.hpp>
#include <array>
#include <cstddef>

namespace viewer {
class WaterWorld;

// Presentation time is local even for remote, deduplicated sound events.
struct WaterSplashes {
    struct Entry {
        glm::vec3 point{0};
        double born = 0;
        float scale = 0;
    };
    static constexpr double duration = .72;
    static constexpr std::size_t capacity = 32;
    std::array<Entry,capacity> entries{};
    std::size_t next = 0;
    double until = 0;
    void emit(glm::vec3 point, double seconds, float scale = 1) {
        entries[next] = {point,seconds,scale};
        next = (next+1)%capacity;
        until = seconds + duration;
    }
};
}
