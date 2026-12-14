#include "bird_sounds.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
std::vector<std::int16_t> birdSound(AudioEffect effect) {
    int ms;
    switch (effect) {
    case AudioEffect::birdCall: ms = 640; break;
    case AudioEffect::birdWings: ms = 182; break;
    case AudioEffect::birdPass: ms = 430; break;
    case AudioEffect::birdImpact: ms = 136; break;
    default: throw std::invalid_argument("Unknown bird sound");
    }
    std::vector<std::int16_t> wave(ms * birdSoundRate / 1000);
    constexpr float tau = 6.28318531f;
    std::uint32_t seed = 0xf25a814u;
    float low = 0, high = 0, phase = 0;
    for (std::size_t i = 0; i < wave.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float noise = float(seed >> 8) / 8388608.f - 1.f;
        const float t = float(i) / float(wave.size() - 1);
        low += .046f * (noise - low);
        high += (.68f - .51f * t) * (noise - high);
        const float air = high - low;
        const auto pulse = [t](float center, float width) {
            const float x = (t - center) / width;
            return std::exp(-x * x);
        };
        float v;
        if (effect == AudioEffect::birdCall) {
            // Two rasping, falling notes with a short upward inflection.
            const float hz = 1310.f - 620.f * t + 370.f * pulse(.54f,.11f) + 52.f * std::sin(65.f*t);
            phase += hz * tau / birdSoundRate;
            v = (pulse(.18f,.12f) + pulse(.63f,.19f)) *
                (.32f * std::sin(phase) + .18f * std::sin(phase*2.03f) + .13f * air);
        } else if (effect == AudioEffect::birdWings) {
            v = (pulse(.24f,.13f) + .56f * pulse(.71f,.15f)) * (2.1f * low + .32f * air);
        } else if (effect == AudioEffect::birdPass) {
            v = (pulse(.32f,.18f) + .64f * pulse(.63f,.23f)) * (.67f * air + 1.65f * low);
        } else {
            phase += (180.f - 130.f*t) * tau / birdSoundRate;
            v = std::exp(-5.f*t) * (.65f * std::sin(phase) + .7f * air);
        }
        const float edge = std::min({1.f, t*45.f, (1.f-t)*30.f});
        wave[i] = static_cast<std::int16_t>(std::clamp(edge*v, -1.f, 1.f) * 31000.f);
    }
    return wave;
}
}
