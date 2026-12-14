#pragma once
#include "audio.hpp"
#include <optional>
#include <string>

namespace viewer {
namespace boid { struct Checkpoint; }

struct BirdAlert {
    std::string warning;
    std::optional<AudioEffect> sound;
    glm::vec3 source{0};
    float gain = 1, pitch = 1;
    void play(AudioSystem& audio) const {
        if (sound) audio.play(*sound, source, gain, pitch);
    }
};

// One per local listener. A frame may repeat or skip simulation ticks.
class BirdFeedback {
public:
    BirdAlert update(const boid::Checkpoint& state, std::uint32_t player,
                     glm::vec3 feet, glm::vec3 view, float height);
private:
    std::uint64_t pass_ = 0;
    int beat_ = -1;
};
} // namespace viewer
