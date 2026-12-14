#pragma once
#include "audio.hpp"

namespace viewer {
constexpr int birdSoundRate = 24000;
// Mono PCM16. Synthesized once at sound system initialization.
std::vector<std::int16_t> birdSound(AudioEffect effect);
}
